// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Private GPU helpers of da_ground.cpp, da_snow.cpp, da_prints.cpp (docs/dead-air/SNOW.md) and EffectPainter.cpp: named
// textures written through UAVs, upload buffers, single-element compute shaders and their dispatch, the windows of the
// trail maps. Not a public header.
#pragma once

#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <utility>

namespace xray::render
{
IReader* open_shader(pcstr shader); // ResourceManager.cpp

namespace da_snow_gpu
{
// Old content without the snow shaders keeps the feature off instead of failing a compile.
inline bool shader_exists(pcstr file)
{
    IReader* reader = open_shader(file);
    const bool exists = !!reader;
    FS.r_close(reader);
    return exists;
}

template <typename T>
void release(T*& object)
{
    if (object)
        object->Release();
    object = nullptr;
}

// A 2D texture under a $user$ name, read by name in the blenders and written through its own UAV. The
// named object is kept for the renderer's lifetime once made (compiled passes hold pointers to it);
// only its surface is replaced, by a 1 x 1 placeholder when the real one goes.
struct Texture
{
    ref_texture named;
    gvk::Texture2D* surface = nullptr;
    gvk::UnorderedAccessView* uav = nullptr;
    u32 width = 0, height = 0;
    gvk::Format format = gvk::FORMAT_UNKNOWN;

    bool live() const { return surface && width > 1; }

    bool create(pcstr name, u32 w, u32 h, gvk::Format fmt, bool with_uav, const void* data = nullptr, u32 pitch = 0)
    {
        drop();
        gvk::Texture2DDesc desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = fmt;
        desc.SampleDesc.Count = 1;
        desc.Usage = with_uav || !data ? gvk::USAGE_DEFAULT : gvk::USAGE_IMMUTABLE;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE | (with_uav ? gvk::BIND_UNORDERED_ACCESS : 0u);
        gvk::SubresourceData init{data, pitch, 0};
        if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, data ? &init : nullptr, &surface)) || !surface)
        {
            surface = nullptr;
            return false;
        }
        if (with_uav && gvk::Failed(HW.pDevice->CreateUnorderedAccessView(surface, nullptr, &uav)))
        {
            uav = nullptr;
            release(surface);
            return false;
        }
        if (!named)
            named = RImplementation.Resources->_CreateTexture(name);
        named->surface_set(surface);
        width = w;
        height = h;
        format = fmt;
        return true;
    }

    // A surface made elsewhere (off the main thread) takes the name's place.
    void adopt(pcstr name, gvk::Texture2D* made, u32 w, u32 h, gvk::Format fmt)
    {
        drop();
        surface = made;
        if (!named)
            named = RImplementation.Resources->_CreateTexture(name);
        named->surface_set(surface);
        width = w;
        height = h;
        format = fmt;
    }

    // A zero 1 x 1 surface: the name resolves and every read of it is "no data".
    void placeholder(pcstr name, gvk::Format fmt)
    {
        const u32 zero[4]{};
        create(name, 1, 1, fmt, false, zero, sizeof(zero));
        width = 1;
        height = 1;
    }

    void drop()
    {
        release(uav);
        release(surface);
        width = height = 0;
    }

    // Renderer shutdown: nothing is kept.
    void destroy()
    {
        if (named)
            named->surface_set(nullptr);
        drop();
        named = nullptr;
    }
};

// A DEFAULT buffer filled with UpdateSubresource.
struct Buffer
{
    gvk::Buffer* buffer = nullptr;
    gvk::ShaderResourceView* srv = nullptr;
    u32 capacity = 0; // elements
    u32 stride = 0;   // 0 = raw (ByteAddressBuffer, 4-byte words)

    bool reserve(u32 elements, u32 element_stride, bool raw)
    {
        if (buffer && elements <= capacity && element_stride == stride)
            return true;
        destroy();
        const u32 count = std::max(elements, 64u);
        gvk::BufferDesc desc{};
        desc.ByteWidth = count * element_stride;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        desc.MiscFlags = raw ? gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : gvk::RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = raw ? 0 : element_stride;
        gvk::ShaderResourceViewDesc view{};
        if (raw)
        {
            view.Format = gvk::FORMAT_R32_TYPELESS;
            view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
            view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
            view.BufferEx.NumElements = desc.ByteWidth / 4;
        }
        else
        {
            view.Format = gvk::FORMAT_UNKNOWN;
            view.ViewDimension = gvk::SRV_DIMENSION_BUFFER;
            view.Buffer.NumElements = count;
        }
        if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)) || !buffer ||
            gvk::Failed(HW.pDevice->CreateShaderResourceView(buffer, &view, &srv)))
        {
            destroy();
            return false;
        }
        capacity = count;
        stride = element_stride;
        return true;
    }

    void upload(CBackend& cmd, const void* data, u32 elements) const
    {
        if (!buffer || !elements)
            return;
        const gvk::Box box{0, 0, 0, elements * stride, 1, 1};
        HW.get_context(cmd.context_id)->UpdateSubresource(buffer, 0, &box, data, 0, 0);
    }

    void destroy()
    {
        release(srv);
        release(buffer);
        capacity = 0;
        stride = 0;
    }
};

// One compute pass: a CS and the textures its blender binds by name.
class CBlender_compute : public IBlender
{
    pcstr m_cs = nullptr;
    xr_vector<std::pair<pcstr, pcstr>> m_textures;

public:
    void setup(pcstr cs, std::initializer_list<std::pair<pcstr, pcstr>> textures)
    {
        m_cs = cs;
        m_textures.assign(textures.begin(), textures.end());
    }
    LPCSTR getComment() override { return "INTERNAL: snow / ground compute"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass(m_cs);
        for (const auto& [name, texture] : m_textures)
            C.r_Texture(name, texture);
        C.r_End();
    }
};

struct Compute
{
    CBlender_compute blender;
    ref_shader shader;

    // The shader's file must exist; false keeps the feature off.
    bool create(pcstr cs, std::initializer_list<std::pair<pcstr, pcstr>> textures)
    {
        string_path file;
        strconcat(file, cs, ".cs");
        if (!shader_exists(file))
            return false;
        blender.setup(cs, textures);
        string_path name;
        strconcat(name, "r2" DELIMITER, cs);
        shader.create(&blender, name);
        return ready();
    }
    bool ready() const
    {
        return shader && shader->E[0] && !shader->E[0]->passes.empty() && shader->E[0]->passes[0]->cs &&
            shader->E[0]->passes[0]->cs->sh;
    }
    void destroy() { shader = nullptr; }
};

// A dispatch with its SRVs at fixed registers and its UAVs from u0.
inline void dispatch(CBackend& cmd, const Compute& pass, u32 gx, u32 gy, u32 gz,
    std::initializer_list<std::pair<u32, gvk::ShaderResourceView*>> srvs,
    std::initializer_list<gvk::UnorderedAccessView*> uavs, const std::function<void()>& constants)
{
    if (!gx || !gy || !gz)
        return;
    cmd.set_Shader(&*pass.shader);
    constants();
    for (const auto& [slot, srv] : srvs)
        cmd.set_Resource(gvk::Stage::CS, slot, srv);
    gvk::Context* context = HW.get_context(cmd.context_id);
    gvk::UnorderedAccessView* bound[4]{};
    const u32 initial[4] = {~0u, ~0u, ~0u, ~0u};
    u32 count = 0;
    for (gvk::UnorderedAccessView* uav : uavs)
        bound[count++] = uav;
    context->CSSetUnorderedAccessViews(0, count, bound, initial);
    cmd.Compute(gx, gy, gz);
    gvk::UnorderedAccessView* none[4]{};
    context->CSSetUnorderedAccessViews(0, count, none, initial);
}

inline int floor_div(int v, int d)
{
    return v >= 0 ? v / d : -((-v + d - 1) / d);
}

// A rectangle of world texels, [x0, x1) x [z0, z1).
struct Rect
{
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    bool empty() const { return x0 >= x1 || z0 >= z1; }
    int width() const { return x1 - x0; }
    int height() const { return z1 - z0; }
};

// The rectangles a toroidal window of n texels newly covers when its first texel moves from (ox, oz)
// to (nx, nz): one strip per axis, or the whole window after a jump.
inline u32 window_strips(int ox, int oz, int nx, int nz, int n, bool valid, Rect out[2])
{
    if (!valid || std::abs(nx - ox) >= n || std::abs(nz - oz) >= n)
    {
        out[0] = {nx, nz, nx + n, nz + n};
        return 1;
    }
    u32 count = 0;
    if (nx > ox)
        out[count++] = {ox + n, nz, nx + n, nz + n};
    else if (nx < ox)
        out[count++] = {nx, nz, ox, nz + n};
    if (nz > oz)
        out[count++] = {nx, oz + n, nx + n, nz + n};
    else if (nz < oz)
        out[count++] = {nx, nz, nx + n, oz};
    return count;
}

// The trail maps, the snow's (da_snow.cpp) and the soft ground's (da_prints.cpp).
namespace trails
{
constexpr int k_tile = 64; // L0 texels per composite / pool tile
constexpr int k_pool = 8;  // L0 texels to a texel of L1
constexpr u32 k_presets = 5;

// configs\engine\tracks.ltx: L0 is the near map, L1 the far one.
struct Maps
{
    std::array<u32, k_presets> near_map, far_map;
    float far_least_radius;

    void Read(const Tuning::Section& in)
    {
        in(near_map, "near_map", 256, 4096);
        in(far_map, "far_map", 256, 4096);
        for (auto* const sides : {&near_map, &far_map})
            for (u32& side : *sides)
                side -= side % u32(k_tile);
        in(far_least_radius, "far_least_radius");
    }
};
inline const Tuning::Table<Maps> g_maps{"engine_tracks"};

// A toroidal trail map: the world texel (x, z) lives at (x mod n, z mod n).
struct Map
{
    Texture tex;
    u32 n = 0;
    float texel = 0.f;
    int org_x = 0, org_z = 0;
    int next_x = 0, next_z = 0; // where the frame's publish placed it; the prepare scrolls it there
    bool valid = false;

    Fvector4 xf() const { return {1.f / texel, float(n), float(org_x), float(org_z)}; }
    Rect window() const { return {org_x, org_z, org_x + int(n), org_z + int(n)}; }
};

// Where a window goes this frame: centred on the camera, in whole steps.
inline void place_window(Map& m, int step)
{
    const Fvector& cam = Device.vCameraPosition;
    const int half = int(m.n) / 2;
    m.next_x = floor_div(int(std::floor(cam.x / m.texel)) - half, step) * step;
    m.next_z = floor_div(int(std::floor(cam.z / m.texel)) - half, step) * step;
}

// Moves a window where the publish placed it; the rectangles it newly covers.
inline u32 move_window(Map& m, Rect out[2])
{
    const u32 count = window_strips(m.org_x, m.org_z, m.next_x, m.next_z, int(m.n), m.valid, out);
    m.org_x = m.next_x;
    m.org_z = m.next_z;
    m.valid = true;
    return count;
}

inline u32 pack_tile(int x, int z) { return u32(x + 32768) | (u32(z + 32768) << 16); }

// The tiles of a map a world rectangle (metres) touches, inside its window.
inline void add_tiles(const Map& m, const Fvector2& lo, const Fvector2& hi, xr_vector<u32>& out)
{
    const Rect w = m.window();
    const int x0 = std::max(int(std::floor(lo.x / m.texel)), w.x0), x1 = std::min(int(std::floor(hi.x / m.texel)), w.x1 - 1);
    const int z0 = std::max(int(std::floor(lo.y / m.texel)), w.z0), z1 = std::min(int(std::floor(hi.y / m.texel)), w.z1 - 1);
    if (x0 > x1 || z0 > z1)
        return;
    for (int tz = floor_div(z0, k_tile); tz <= floor_div(z1, k_tile); ++tz)
        for (int tx = floor_div(x0, k_tile); tx <= floor_div(x1, k_tile); ++tx)
            out.push_back(pack_tile(tx, tz));
}

inline void add_rect_tiles(const Rect& r, xr_vector<u32>& out)
{
    if (r.empty())
        return;
    for (int tz = floor_div(r.z0, k_tile); tz <= floor_div(r.z1 - 1, k_tile); ++tz)
        for (int tx = floor_div(r.x0, k_tile); tx <= floor_div(r.x1 - 1, k_tile); ++tx)
            out.push_back(pack_tile(tx, tz));
}

inline void unique(xr_vector<u32>& v)
{
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
}
} // namespace trails
} // namespace da_snow_gpu
} // namespace xray::render
