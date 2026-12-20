// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain in the picture (da_voxel.h). The core's stream says which chunks the eye needs and meshes them on
// its own threads; here they live in one vertex and one index buffer - ranges handed out first fit, a chunk that comes
// or goes is one copy - and a pass is one indirect call over the chunks its frustum holds. The vertex shader reads the
// vertices by index (r3\da_voxel_vs.h), so the chunks of every level share one draw state.
//
// What the surface is made of is not in the vertices: the pixel reads the material and the height of the column under
// it from two maps of the whole terrain (r3\da_voxel.ps), so a far chunk has the near one's relief and borders.
#include "stdafx.h"
#include "da_voxel.h"
#include "da_veg.h"
#include "da_veg_internal.h"
#include "SH_Texture.h"
#include "xrRender_console.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/VoxelTerrain.h"
#include "xrCDB/Frustum.h"

#include <bit>

namespace xray::render::RENDER_NAMESPACE
{
float ps_r__voxel_detail = 1.f;

namespace
{
using da_veg::GpuBuffer;

// A vertex (xrVoxel.h vox_vertex) and a draw's arguments, in words.
constexpr u32 kVertex = sizeof(vox_vertex);
constexpr u32 kArgWords = 5;
// What a frame takes in of new meshes while the game runs.
constexpr u64 kUploadBytes = 4ull << 20;
// The mips of the map of the materials: a texel of the last covers 64 columns.
constexpr u32 kIdMips = 7;
// The view, the sun's cascades, the rain's map, the frame's local lights.
constexpr u32 kView = 0, kCascade = 1, kRain = kCascade + R__NUM_SUN_CASCADES, kLights = kRain + 1, kPasses = kLights + 1;
constexpr u32 kNone = u32(-1);

// A draw's record (r3\da_voxel_vs.h).
struct DrawRecord
{
    Fvector base;
    float unit;
    u32 first_vertex;
    float morph_start, morph_scale;
    u32 level;
};
static_assert(sizeof(DrawRecord) == 32);

// The free parts of a buffer, in elements, sorted by their place.
class Ranges
{
    struct Part
    {
        u32 at, count;
    };
    xr_vector<Part> m_free;

public:
    void clear() { m_free.clear(); }
    u32 take(u32 count)
    {
        const auto it = std::find_if(m_free.begin(), m_free.end(), [count](const Part& p) { return p.count >= count; });
        if (it == m_free.end())
            return kNone;
        const u32 at = it->at;
        it->at += count;
        it->count -= count;
        if (!it->count)
            m_free.erase(it);
        return at;
    }
    void give(u32 at, u32 count)
    {
        if (!count)
            return;
        auto next = std::lower_bound(m_free.begin(), m_free.end(), at, [](const Part& p, u32 v) { return p.at < v; });
        const bool joins_next = next != m_free.end() && at + count == next->at;
        if (next != m_free.begin() && (next - 1)->at + (next - 1)->count == at)
        {
            (next - 1)->count += count + (joins_next ? next->count : 0);
            if (joins_next)
                m_free.erase(next);
        }
        else if (joins_next)
        {
            next->at = at;
            next->count += count;
        }
        else
            m_free.insert(next, {at, count});
    }
};

struct Chunk
{
    u32 serial{}; // 0: none
    u32 first_vertex{}, vertices{}, first_index{}, indices{}, level{};
    Fvector base{};
    float unit{};
    Fbox box{};
};

struct Pass
{
    GpuBuffer args, recs;
    u32 count{}, frame{kNone};
};

struct Map
{
    gvk::Texture2D* tex{};
    gvk::ShaderResourceView* srv{};
    gvk::ShaderResourceView* unorm{}; // the same texels for the rays, whose textures are all of floats
    void release()
    {
        _RELEASE(unorm);
        _RELEASE(srv);
        _RELEASE(tex);
    }
};

class CBlender_da_voxel : public IBlender
{
    bool m_shadow;

public:
    explicit CBlender_da_voxel(bool shadow) : m_shadow(shadow) {}
    LPCSTR getComment() override { return "INTERNAL: voxel terrain"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        if (m_shadow)
        {
            C.r_Pass("da_voxel_shadow", "null", FALSE, TRUE, TRUE, FALSE);
            C.r_End();
            return;
        }
        C.r_Pass("da_voxel", "da_voxel", FALSE, TRUE, TRUE);
        C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
        C.r_StencilRef(0x01);
        C.r_dx11Texture("s_puddle_fill", r2_RT_puddle_fill);
        C.r_dx11Texture("s_water_ripple", r2_RT_water_ripple "0");
        C.r_dx11Texture("s_water_field", r2_RT_water_field);
        C.r_dx11Texture("s_grass_cover", "$user$grass_cover");
        C.r_dx11Texture("s_grass_clumps", "$user$grass_clumps");
        C.r_dx11Texture("s_grass_tufts", "$user$grass_tufts");
        C.r_dx11Sampler("smp_base");
        C.r_dx11Sampler("smp_linear");
        C.r_dx11Sampler("smp_rtlinear");
        C.r_End();
    }
};

struct MaterialTextures
{
    ref_texture map[3]; // the colour, the bump, the bump's error and relief
    gvk::ShaderResourceView* seen[3]{};
};

struct State
{
    bool active{};
    vox_stream* stream{};
    float detail{};
    u32 field_serial{};
    ref_shader s_draw, s_shadow;

    // The chunks' meshes.
    gvk::Buffer *vb{}, *ib{};
    gvk::ShaderResourceView* vb_srv{};
    u32 vb_cap{}, ib_cap{};
    Ranges vb_free, ib_free;
    xr_vector<Chunk> chunks; // by the mesh's id
    u32 chunk_serial{};
    // The backend wants a geometry; the vertex shader reads none of its stream.
    VertexStagingBuffer stub_vb;
    IndexStagingBuffer stub_ib;
    ref_geom geom;

    // This frame's chunks, the nearest first, and how they slide from level to level.
    xr_vector<u32> drawn;
    Fvector eye{};
    float eye_over{};
    float morph_start[VOX_MAX_LEVELS]{}, morph_scale[VOX_MAX_LEVELS]{};

    Pass passes[kPasses];
    // The local lights' draws, one light's after the other's in their pass.
    struct LightDraws
    {
        const void* key;
        u32 first, count;
    };
    xr_vector<LightDraws> lights;
    xr_vector<u32> light_args;
    xr_vector<DrawRecord> light_recs;

    // The maps of the topmost surface.
    Map ids, heights;
    vox_desc desc{};

    xr_vector<MaterialTextures> materials;
    GpuBuffer mats;
    u32 bindless{gvk::kBindlessInvalid}, bindless_count{};
    u64 cpu_ticks{}; // of da_voxel_frame, for r__gpu_log
    u32 cpu_frames{};
};
State g;

bool ready(const ref_shader& s, bool ps)
{
    if (!s || !s->E[0] || s->E[0]->passes.empty())
        return false;
    const ref_pass& p = s->E[0]->passes[0];
    return p->vs && p->vs->sh && (!ps || (p->ps && p->ps->sh));
}

const CVoxelTerrain* terrain()
{
    const CVoxelTerrain* T = g_pGameLevel ? &g_pGameLevel->Terrain : nullptr;
    return T && T->Exists() ? T : nullptr;
}

// ---- the chunks' buffers ---------------------------------------------------------------------------------------------

bool create_mesh_buffer(u32 bytes, bool index, gvk::Buffer*& buf, gvk::ShaderResourceView** srv)
{
    gvk::BufferDesc desc{};
    desc.ByteWidth = bytes;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | (index ? gvk::BIND_INDEX_BUFFER : gvk::BIND_VERTEX_BUFFER);
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &buf)))
        return false;
    buf->SetDebugName(index ? "voxel terrain indices" : "voxel terrain vertices");
    if (!srv)
        return true;
    gvk::ShaderResourceViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    view.BufferEx.NumElements = bytes / 4;
    return SUCCEEDED(HW.pDevice->CreateShaderResourceView(buf, &view, srv));
}

// Room for a mesh: a full buffer grows by half and keeps what it held.
u32 take_room(gvk::Context* ctx, bool index, u32 count)
{
    Ranges& free = index ? g.ib_free : g.vb_free;
    if (const u32 at = free.take(count); at != kNone)
        return at;
    gvk::Buffer*& held = index ? g.ib : g.vb;
    u32& cap = index ? g.ib_cap : g.vb_cap;
    const u32 stride = index ? u32(sizeof(u16)) : kVertex;
    const u32 grown = (std::max(cap + cap / 2, cap + count + (index ? 1u << 18 : 1u << 17)) + 1) & ~1u;
    gvk::Buffer* buf = nullptr;
    gvk::ShaderResourceView* srv = nullptr;
    if (!create_mesh_buffer(grown * stride, index, buf, index ? nullptr : &srv))
    {
        _RELEASE(buf);
        return kNone;
    }
    if (held)
    {
        const gvk::Box box{0, 0, 0, cap * stride, 1, 1};
        ctx->CopySubresourceRegion(buf, 0, 0, 0, 0, held, 0, &box);
    }
    if (!index)
    {
        _RELEASE(g.vb_srv);
        g.vb_srv = srv;
    }
    _RELEASE(held);
    held = buf;
    free.give(cap, grown - cap);
    cap = grown;
    return free.take(count);
}

constexpr u32 even(u32 n) { return (n + 1) & ~1u; }

void drop_chunk(u32 id)
{
    if (id >= g.chunks.size() || !g.chunks[id].serial)
        return;
    Chunk& c = g.chunks[id];
    g.vb_free.give(c.first_vertex, c.vertices);
    g.ib_free.give(c.first_index, even(c.indices));
    c = {};
}

void take_chunk(gvk::Context* ctx, const vox_mesh& m)
{
    drop_chunk(m.id);
    if (m.id >= g.chunks.size())
        g.chunks.resize(m.id + 64);
    if (!m.index_count)
        return;
    const u32 room = even(m.index_count); // the copies are of whole words
    const u32 v = take_room(ctx, false, m.vertex_count), i = take_room(ctx, true, room);
    if (v == kNone || i == kNone)
    {
        g.vb_free.give(v, v == kNone ? 0 : m.vertex_count);
        g.ib_free.give(i, i == kNone ? 0 : room);
        Msg("! [voxel] no video memory for a chunk of the terrain");
        return;
    }
    const gvk::Box vbox{v * kVertex, 0, 0, (v + m.vertex_count) * kVertex, 1, 1};
    ctx->UpdateSubresource(g.vb, 0, &vbox, m.vertices, 0, 0);
    const gvk::Box ibox{u32(i * sizeof(u16)), 0, 0, u32((i + room) * sizeof(u16)), 1, 1};
    static xr_vector<u16> padded;
    const u16* indices = m.indices;
    if (room != m.index_count)
    {
        padded.assign(m.indices, m.indices + m.index_count);
        padded.push_back(0);
        indices = padded.data();
    }
    ctx->UpdateSubresource(g.ib, 0, &ibox, indices, 0, 0);

    Chunk& c = g.chunks[m.id];
    c.serial = ++g.chunk_serial;
    c.first_vertex = v;
    c.vertices = m.vertex_count;
    c.first_index = i;
    c.indices = m.index_count;
    c.level = m.level;
    c.unit = g.desc.voxel * float(1u << m.level) / float(VOX_UNIT);
    const float side = float(VOX_CHUNK << m.level) * g.desc.voxel;
    c.base.set(g.desc.origin[0] + float(m.x) * side, g.desc.origin[1] + 32768.f * c.unit, g.desc.origin[2] + float(m.z) * side);
    c.box.vMin.set(m.box.lo[0], m.box.lo[1], m.box.lo[2]);
    c.box.vMax.set(m.box.hi[0], m.box.hi[1], m.box.hi[2]);
}

// ---- the maps --------------------------------------------------------------------------------------------------------

bool create_map(Map& t, gvk::Format format, u32 mips, pcstr name)
{
    t.release();
    gvk::Texture2DDesc desc{};
    desc.Width = g.desc.size[0];
    desc.Height = g.desc.size[1];
    desc.MipLevels = mips;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &t.tex)))
        return false;
    t.tex->SetDebugName(name);
    if (format != gvk::FORMAT_R8_TYPELESS)
        return SUCCEEDED(HW.pDevice->CreateShaderResourceView(t.tex, nullptr, &t.srv));
    gvk::ShaderResourceViewDesc view{};
    view.ViewDimension = gvk::SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = mips;
    view.Format = gvk::FORMAT_R8_UINT;
    if (FAILED(HW.pDevice->CreateShaderResourceView(t.tex, &view, &t.srv)))
        return false;
    view.Format = gvk::FORMAT_R8_UNORM;
    return SUCCEEDED(HW.pDevice->CreateShaderResourceView(t.tex, &view, &t.unorm));
}

// The most frequent of four; of four strangers one by its place, so a border keeps its mixture.
u8 most_frequent(const u8 m[4], u32 at)
{
    for (u32 i = 0; i < 3; ++i)
        for (u32 k = i + 1; k < 4; ++k)
            if (m[i] == m[k])
                return m[i];
    return m[at & 3];
}

// The maps over a rectangle of columns, in strips: a large terrain is read piece by piece.
void update_maps(gvk::Context* ctx, const vox_field* field, u32 x0, u32 z0, u32 x1, u32 z1)
{
    constexpr u32 kCoarse = 1u << (kIdMips - 1), kStrip = 256;
    static_assert(kStrip % kCoarse == 0);
    x0 &= ~(kCoarse - 1);
    z0 &= ~(kCoarse - 1);
    x1 = std::min((x1 + kCoarse - 1) & ~(kCoarse - 1), g.desc.size[0]);
    z1 = std::min((z1 + kCoarse - 1) & ~(kCoarse - 1), g.desc.size[1]);
    if (x0 >= x1 || z0 >= z1)
        return;
    const u32 w = x1 - x0;
    xr_vector<u16> tops(size_t(w) * kStrip);
    xr_vector<u8> level(size_t(w) * kStrip), up;
    for (u32 z = z0; z < z1; z += kStrip)
    {
        const u32 d = std::min(kStrip, z1 - z);
        level.resize(size_t(w) * d);
        vox_read_top(field, x0, z, w, d, tops.data(), level.data());
        const gvk::Box box{x0, z, 0, x1, z + d, 1};
        ctx->UpdateSubresource(g.heights.tex, 0, &box, tops.data(), w * sizeof(u16), 0);
        ctx->UpdateSubresource(g.ids.tex, 0, &box, level.data(), w, 0);
        u32 lw = w, ld = d;
        for (u32 mip = 1; mip < kIdMips; ++mip)
        {
            const u32 uw = lw / 2, ud = ld / 2;
            if (!uw || !ud)
                break;
            up.resize(size_t(uw) * ud);
            for (u32 j = 0; j < ud; ++j)
                for (u32 i = 0; i < uw; ++i)
                {
                    const u8* row = level.data() + size_t(j * 2) * lw + i * 2;
                    const u8 four[4] = {row[0], row[1], row[lw], row[lw + 1]};
                    up[size_t(j) * uw + i] = most_frequent(four, i + j * 2);
                }
            const gvk::Box mbox{x0 >> mip, z >> mip, 0, (x0 >> mip) + uw, (z >> mip) + ud, 1};
            ctx->UpdateSubresource(g.ids.tex, mip, &mbox, up.data(), uw, 0);
            level.swap(up);
            lw = uw;
            ld = ud;
        }
    }
}

// ---- the materials ---------------------------------------------------------------------------------------------------

void create_materials(const CVoxelTerrain& T)
{
    g.materials.clear();
    for (const CVoxelTerrain::Material& m : T.Materials())
    {
        MaterialTextures& t = g.materials.emplace_back();
        if (!m.texture.size())
            continue;
        t.map[0] = RImplementation.Resources->_CreateTexture(m.texture.c_str());
        const shared_str bump = RImplementation.Resources->m_textures_description.GetBumpName(m.texture);
        if (!bump.size())
            continue;
        t.map[1] = RImplementation.Resources->_CreateTexture(bump.c_str());
        string_path error;
        strconcat(error, bump.c_str(), "#");
        t.map[2] = RImplementation.Resources->_CreateTexture(error);
    }
}

// The textures the pixels read by their slots. A texture the streaming gave another chain of mips has another view: the
// table is written anew into a range of its own, the old one goes when the frames that read it are done.
void refresh_materials(gvk::Context* ctx, const CVoxelTerrain& T)
{
    if (g.materials.empty())
        return;
    bool changed = g.bindless == gvk::kBindlessInvalid;
    static xr_vector<gvk::Resource*> resources;
    resources.clear();
    for (MaterialTextures& t : g.materials)
        for (u32 k = 0; k < 3; ++k)
        {
            if (!t.map[k])
                continue;
            t.map[k]->m_bound_frame.store(Device.dwFrame, std::memory_order_relaxed);
            t.map[k]->Prepare();
            gvk::ShaderResourceView* view = t.map[k]->get_SRView();
            changed |= view != t.seen[k];
            t.seen[k] = view;
            gvk::Resource* resource = nullptr;
            if (view)
                view->GetResource(&resource);
            if (resource)
            {
                resources.push_back(resource);
                resource->Release(); // (the view keeps it)
            }
        }
    gvk::RequireRead(ctx, resources.data(), u32(resources.size()));
    if (!changed)
        return;

    const u32 count = u32(g.materials.size()) * 3;
    const u32 base = gvk::AllocateBindless(HW.pDevice, count);
    if (base == gvk::kBindlessInvalid)
        return;
    // (r3\da_voxel.ps da_voxel_mats)
    struct Row
    {
        u32 map[3], steep;
        float per_metre;
        u32 spare[3];
    };
    static_assert(sizeof(Row) == 32);
    Row rows[VOX_MAX_MATERIALS + 1]{};
    for (u32 i = 0; i < g.materials.size(); ++i)
    {
        Row& r = rows[i];
        for (u32 k = 0; k < 3; ++k)
        {
            gvk::ShaderResourceView* view = g.materials[i].seen[k];
            gvk::WriteBindless(HW.pDevice, base + i * 3 + k, view);
            r.map[k] = view ? base + i * 3 + k : kNone;
        }
        const CVoxelTerrain::Material& m = T.Materials()[i];
        r.steep = std::min<u32>(m.steep, u32(g.materials.size()) - 1);
        r.per_metre = 1.f / std::max(m.tile, 0.05f);
    }
    // The maps' place, for the rays: the corner, columns a metre.
    const float place[4] = {g.desc.origin[0], g.desc.origin[2], 1.f / g.desc.voxel, 0.f};
    std::memcpy(&rows[VOX_MAX_MATERIALS], place, sizeof(place));
    ctx->UpdateSubresource(g.mats.buf, 0, nullptr, rows, 0, 0);
    gvk::FreeBindless(HW.pDevice, g.bindless, g.bindless_count);
    g.bindless = base;
    g.bindless_count = count;
}

// ---- the passes' draws -----------------------------------------------------------------------------------------------

void append_draw(const Chunk& c, xr_vector<u32>& args, xr_vector<DrawRecord>& recs)
{
    const u32 a[kArgWords] = {c.indices, 1, c.first_index, 0, 0};
    args.insert(args.end(), a, a + kArgWords);
    recs.push_back({c.base, c.unit, c.first_vertex, g.morph_start[c.level], g.morph_scale[c.level], c.level});
}

void upload_pass(CBackend& cmd, Pass& p, const xr_vector<u32>& args, const xr_vector<DrawRecord>& recs)
{
    p.count = u32(recs.size());
    p.frame = Device.dwFrame;
    if (!p.count)
        return;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const gvk::Box abox{0, 0, 0, u32(args.size() * sizeof(u32)), 1, 1}, rbox{0, 0, 0, u32(recs.size() * sizeof(DrawRecord)), 1, 1};
    ctx->UpdateSubresource(p.args.buf, 0, &abox, args.data(), 0, 0);
    ctx->UpdateSubresource(p.recs.buf, 0, &rbox, recs.data(), 0, 0);
}

// The pass's buffers hold `draws` at least. On the main thread, before a list of the frame names them.
bool reserve_pass(Pass& p, u32 draws)
{
    if (p.recs.srv && p.recs.bytes >= draws * sizeof(DrawRecord))
        return true;
    draws += draws / 2;
    return da_veg::make_buffer(p.args, draws * kArgWords * 4, nullptr, false, true, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, "voxel terrain draws") &&
        da_veg::make_buffer(p.recs, draws * sizeof(DrawRecord), nullptr, false, true, 0, "voxel terrain records");
}

// The chunks inside a transform's four side planes.
void cut(CBackend& cmd, u32 pass, const Fmatrix& combine)
{
    CFrustum frustum;
    Fmatrix m = combine;
    frustum.CreateFromMatrix(m, FRUSTUM_P_LRTB);
    xr_vector<u32> args;
    xr_vector<DrawRecord> recs;
    args.reserve(g.drawn.size() * kArgWords);
    recs.reserve(g.drawn.size());
    for (const u32 id : g.drawn)
    {
        const Chunk& c = g.chunks[id];
        u32 mask = frustum.getMask();
        if (frustum.testAABB(c.box.data(), mask) != fcvNone)
            append_draw(c, args, recs);
    }
    upload_pass(cmd, g.passes[pass], args, recs);
}

void draw(CBackend& cmd, const ref_shader& shader, const Pass& p, u32 first, u32 count)
{
    cmd.set_Element(shader->E[0]);
    cmd.set_CullMode(CULL_CCW);
    cmd.set_c("da_voxel_draw", std::bit_cast<float>(first), g.eye.x, g.eye.z, g.eye_over * g.eye_over);
    cmd.SRVSManager.SetVSResource(1, g.vb_srv);
    cmd.SRVSManager.SetVSResource(2, p.recs.srv);
    cmd.set_Geometry(g.geom);
    HW.get_context(cmd.context_id)->IASetIndexBuffer(g.ib, gvk::FORMAT_R16_UINT, 0);
    cmd.RenderIndirect(p.args.buf, first * kArgWords * 4, count);
    for (const u32 slot : {1u, 2u})
        cmd.SRVSManager.SetVSResource(slot, nullptr);
}

bool holds(u32 pass) { return g.active && g.passes[pass].frame == Device.dwFrame && g.passes[pass].count; }

void draw_shadow(CBackend& cmd, u32 pass, u32 first, u32 count)
{
    draw(cmd, g.s_shadow, g.passes[pass], first, count);
    cmd.SRVSManager.Apply(cmd.context_id);
}

Fvector nearest_point(const Fbox& b, const Fvector& p)
{
    return {std::clamp(p.x, b.vMin.x, b.vMax.x), std::clamp(p.y, b.vMin.y, b.vMax.y), std::clamp(p.z, b.vMin.z, b.vMax.z)};
}

// What the eye needs now, the buffers brought up to it.
void stream_frame(CBackend& cmd, bool wait)
{
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    g.eye = Device.vCameraPosition;
    const float eye[3] = {g.eye.x, g.eye.y, g.eye.z};
    vox_frame f;
    vox_stream_update(g.stream, eye, kUploadBytes, wait, &f);
    for (u32 i = 0; i < f.freed_count; ++i)
        drop_chunk(f.freed[i]);
    for (u32 i = 0; i < f.upload_count; ++i)
        take_chunk(ctx, f.uploads[i]);

    float start[VOX_MAX_LEVELS], end[VOX_MAX_LEVELS];
    vox_stream_morph(g.stream, start, end, &g.eye_over);
    for (u32 i = 0; i < VOX_MAX_LEVELS; ++i)
    {
        g.morph_start[i] = start[i];
        g.morph_scale[i] = 1.f / std::max(end[i] - start[i], 1e-3f);
    }

    static xr_vector<std::pair<float, u32>> order;
    order.clear();
    for (u32 i = 0; i < f.draw_count; ++i)
        if (const u32 id = f.draws[i]; id < g.chunks.size() && g.chunks[id].serial)
            order.push_back({nearest_point(g.chunks[id].box, g.eye).distance_to_sqr(g.eye), id});
    std::sort(order.begin(), order.end());
    g.drawn.clear();
    for (const auto& [distance, id] : order)
        g.drawn.push_back(id);
}
} // namespace

bool da_voxel_active() { return g.active; }

void da_voxel_level_load()
{
    const CVoxelTerrain* T = terrain();
    if (!T || GEnv.isDedicatedServer)
        return;
    if (const gvk::NativeCaps* caps = gvk::GetNativeCaps(HW.pDevice); !caps || !caps->bindless)
    {
        Msg("! [voxel] the graphics device has no bindless textures: the voxel terrain is not drawn");
        return;
    }
    CTimer timer;
    timer.Start();
    static CBlender_da_voxel b_draw(false), b_shadow(true);
    g.s_draw.create(&b_draw, "r2" DELIMITER "da_voxel");
    g.s_shadow.create(&b_shadow, "r2" DELIMITER "da_voxel_shadow");
    if (!ready(g.s_draw, true) || !ready(g.s_shadow, false))
    {
        Msg("! [voxel] the terrain's shaders are missing: it is not drawn");
        return;
    }
    static const VertexElement decl[] = {{0, 0, gvk::DECLTYPE_FLOAT1, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};
    constexpr u32 kStubBytes = 65536 * sizeof(float);
    g.stub_vb.Create(kStubBytes);
    ZeroMemory(g.stub_vb.Map(), kStubBytes);
    g.stub_vb.Unmap(true);
    g.stub_ib.Create(16);
    ZeroMemory(g.stub_ib.Map(), 16);
    g.stub_ib.Unmap(true);
    g.geom.create(decl, g.stub_vb, g.stub_ib);

    g.desc = T->Desc();
    g.field_serial = T->Serial();
    if (!create_map(g.ids, gvk::FORMAT_R8_TYPELESS, kIdMips, "voxel terrain materials") ||
        !create_map(g.heights, gvk::FORMAT_R16_UNORM, 1, "voxel terrain heights") ||
        !da_veg::make_buffer(g.mats, (VOX_MAX_MATERIALS + 1) * 32, nullptr, false, true, 0, "voxel terrain palette"))
    {
        Msg("! [voxel] no video memory for the terrain's maps: it is not drawn");
        da_voxel_level_unload();
        return;
    }
    update_maps(HW.get_context(CHW::IMM_CTX_ID), T->Field(), 0, 0, g.desc.size[0], g.desc.size[1]);
    create_materials(*T);

    g.detail = ps_r__voxel_detail;
    const vox_stream_desc desc{0, g.detail, 1};
    g.stream = vox_stream_create(&desc);
    vox_stream_set(g.stream, T->Field(), nullptr);
    g.active = true;
    CGpuTimers::RegisterField("terrain_cpu", [] {
        const float ms = g.cpu_frames ? float(double(g.cpu_ticks) * 1000.0 / double(CPU::qpc_freq) / g.cpu_frames) : 0.f;
        g.cpu_ticks = 0;
        g.cpu_frames = 0;
        return ms;
    });
    Msg("* [voxel] terrain: %u x %u columns of %.2f m, %u materials, ready in %.0f ms", g.desc.size[0], g.desc.size[1], g.desc.voxel,
        u32(g.materials.size()), timer.GetElapsed_sec() * 1000.f);
}

void da_voxel_level_unload()
{
    g.active = false;
    if (g.stream)
        vox_stream_destroy(std::exchange(g.stream, nullptr));
    g.chunks.clear();
    g.drawn.clear();
    g.lights.clear();
    _RELEASE(g.vb_srv);
    _RELEASE(g.vb);
    _RELEASE(g.ib);
    g.vb_cap = g.ib_cap = 0;
    g.vb_free.clear();
    g.ib_free.clear();
    for (Pass& p : g.passes)
    {
        p.args.release();
        p.recs.release();
        p.count = 0;
        p.frame = kNone;
    }
    g.ids.release();
    g.heights.release();
    g.mats.release();
    g.materials.clear();
    if (g.bindless != gvk::kBindlessInvalid)
        gvk::FreeBindless(HW.pDevice, std::exchange(g.bindless, gvk::kBindlessInvalid), std::exchange(g.bindless_count, 0u));
    g.geom.destroy();
    g.stub_vb.Release();
    g.stub_ib.Release();
    g.s_draw.destroy();
    g.s_shadow.destroy();
}

void da_voxel_destroy() { da_voxel_level_unload(); }

void da_voxel_frame(CBackend& cmd)
{
    const CVoxelTerrain* T = g.active ? terrain() : nullptr;
    if (!T)
        return;
    const u64 t0 = CPU::QPC();
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    if (const u32 serial = T->Serial(); serial != g.field_serial)
    {
        const Fbox b = T->ChangedSince(g.field_serial);
        g.field_serial = serial;
        if (b.is_valid())
        {
            const vox_box box{{b.vMin.x, b.vMin.y, b.vMin.z}, {b.vMax.x, b.vMax.y, b.vMax.z}};
            vox_stream_set(g.stream, T->Field(), &box);
            const auto column = [](float at, u32 axis, float round) {
                return u32(std::clamp((at - g.desc.origin[axis * 2]) / g.desc.voxel + round, 0.f, float(g.desc.size[axis])));
            };
            update_maps(ctx, T->Field(), column(b.vMin.x, 0, -1.f), column(b.vMin.z, 1, -1.f), column(b.vMax.x, 0, 2.f), column(b.vMax.z, 1, 2.f));
        }
    }
    if (g.detail != ps_r__voxel_detail)
    {
        g.detail = ps_r__voxel_detail;
        vox_stream_detail(g.stream, g.detail);
    }
    refresh_materials(ctx, *T);
    // (While the level starts the whole view is waited for: some fifty milliseconds, once.)
    stream_frame(cmd, Device.dwPrecacheFrame > 0 || g.drawn.empty());
    for (u32 i = 0; i < kLights; ++i)
        if (!reserve_pass(g.passes[i], std::max(u32(g.drawn.size()), 128u)))
            return;
    cut(cmd, kView, Device.mFullTransform);
    g.cpu_ticks += CPU::QPC() - t0;
    ++g.cpu_frames;
}

void da_voxel_render_gbuffer(CBackend& cmd)
{
    if (!holds(kView))
        return;
    PIX_EVENT_CTX(cmd, VOXEL_TERRAIN);
    CGpuTimerScope gpu(CGpuTimers::Terrain);
    cmd.set_xform_world(Fidentity);
    cmd.set_Element(g.s_draw->E[0]);
    cmd.set_c("da_voxel_field", g.desc.origin[0], g.desc.origin[1], g.desc.origin[2], g.desc.voxel / float(VOX_UNIT));
    cmd.set_c("da_voxel_map", 1.f / g.desc.voxel, 1.f / float(g.desc.size[0]), 1.f / float(g.desc.size[1]), float(kIdMips - 1));
    cmd.SRVSManager.SetPSResource(1, g.ids.srv);
    cmd.SRVSManager.SetPSResource(2, g.heights.srv);
    cmd.SRVSManager.SetPSResource(3, g.mats.srv);
    draw(cmd, g.s_draw, g.passes[kView], 0, g.passes[kView].count);
    for (const u32 slot : {1u, 2u, 3u})
        cmd.SRVSManager.SetPSResource(slot, nullptr);
    cmd.SRVSManager.Apply(cmd.context_id);
}

// The rays shade the near and the middle map's reach from what stands still, the terrain among it (da_rt_scene.cpp).
bool da_voxel_casts(u32 cascade) { return g.active && !(cascade < 2 && da_rt_skip_static_casters()); }

void da_voxel_cut_cascade(CBackend& cmd, u32 cascade, const Fmatrix& combine) { cut(cmd, kCascade + cascade, combine); }

void da_voxel_render_cascade(CBackend& cmd, u32 cascade)
{
    if (holds(kCascade + cascade))
        draw_shadow(cmd, kCascade + cascade, 0, g.passes[kCascade + cascade].count);
}

void da_voxel_cut_rain(CBackend& cmd, const Fmatrix& combine)
{
    if (g.active)
        cut(cmd, kRain, combine);
}

void da_voxel_render_rain(CBackend& cmd)
{
    if (holds(kRain))
        draw_shadow(cmd, kRain, 0, g.passes[kRain].count);
}

void da_voxel_lights_prepare(CBackend& cmd, const DaVegLight* lights, u32 count)
{
    if (!g.active)
        return;
    Pass& p = g.passes[kLights];
    if (p.frame != Device.dwFrame)
    {
        p.frame = Device.dwFrame;
        p.count = 0;
        g.lights.clear();
        g.light_args.clear();
        g.light_recs.clear();
    }
    for (u32 i = 0; i < count; ++i)
    {
        const DaVegLight& L = lights[i];
        CFrustum frustum;
        Fmatrix m = L.combine;
        frustum.CreateFromMatrix(m, FRUSTUM_P_LRTB);
        const u32 first = u32(g.light_recs.size());
        for (const u32 id : g.drawn)
        {
            const Chunk& c = g.chunks[id];
            if (nearest_point(c.box, L.position).distance_to_sqr(L.position) > L.range * L.range)
                continue;
            u32 mask = frustum.getMask();
            if (frustum.testAABB(c.box.data(), mask) != fcvNone)
                append_draw(c, g.light_args, g.light_recs);
        }
        if (const u32 n = u32(g.light_recs.size()) - first)
            g.lights.push_back({L.key, first, n});
    }
    if (g.light_recs.empty())
        return;
    if (reserve_pass(p, u32(g.light_recs.size())))
        upload_pass(cmd, p, g.light_args, g.light_recs);
    else
        p.count = 0;
}

bool da_voxel_light_casts(const void* light)
{
    return holds(kLights) && std::any_of(g.lights.begin(), g.lights.end(), [light](const State::LightDraws& d) { return d.key == light; });
}

void da_voxel_render_light(CBackend& cmd, const void* light)
{
    if (!holds(kLights))
        return;
    for (const State::LightDraws& d : g.lights)
        if (d.key == light)
            draw_shadow(cmd, kLights, d.first, d.count);
}

bool da_voxel_maps(DaVoxelMaps& out)
{
    const CVoxelTerrain* T = g.active ? terrain() : nullptr;
    if (!T)
        return false;
    out.heights = g.heights.srv;
    out.ids = g.ids.srv;
    out.origin.set(g.desc.origin[0], g.desc.origin[1], g.desc.origin[2]);
    out.voxel = g.desc.voxel;
    out.unit = g.desc.voxel / float(VOX_UNIT);
    out.size[0] = g.desc.size[0];
    out.size[1] = g.desc.size[1];
    out.serial = g.field_serial;
    out.grass = 0;
    for (u32 i = 0; i < T->Materials().size(); ++i)
        out.grass |= T->Materials()[i].flags & VOX_MATERIAL_GRASS ? 1u << i : 0u;
    return true;
}

bool da_voxel_changed(u32& serial, Fbox& box)
{
    const CVoxelTerrain* T = g.active ? terrain() : nullptr;
    if (!T || serial == g.field_serial)
        return false;
    box = T->ChangedSince(serial);
    serial = g.field_serial;
    return box.is_valid();
}

void da_voxel_ground_constants(CBackend& cmd, const DaVoxelMaps& maps)
{
    static const shared_str c_place("da_vx_place"), c_form("da_vx_form"), c_grass("da_vx_grass");
    cmd.set_c(c_place, maps.origin.x, maps.origin.y, maps.origin.z, maps.heights ? 1.f / maps.voxel : 0.f);
    cmd.set_c(c_form, float(maps.size[0]), float(maps.size[1]), maps.unit * 65535.f, 0.f);
    cmd.set_c(c_grass, float(maps.grass & 0xFFFFu), float(maps.grass >> 16), 0.f, 0.f);
}

bool da_voxel_rays(DaVoxelRays& out, xr_vector<DaVoxelChunk>& chunks)
{
    chunks.clear();
    if (!g.active || g.drawn.empty() || g.bindless == gvk::kBindlessInvalid)
        return false;
    for (const u32 id : g.drawn)
    {
        const Chunk& c = g.chunks[id];
        chunks.push_back({id, c.serial, c.first_vertex, c.vertices, c.first_index, c.indices, c.base, c.unit});
    }
    // (Their order is the same from frame to frame: the top-level structure is then updated, not built.)
    std::sort(chunks.begin(), chunks.end(), [](const DaVoxelChunk& a, const DaVoxelChunk& b) { return a.id < b.id; });
    out = {g.vb, g.ib, g.mats.buf, g.ids.unorm};
    return true;
}
} // namespace xray::render::RENDER_NAMESPACE
