// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "Layers/Vulkan/Render/ResourceManager.h"

#include "Layers/Vulkan/Core/gvk_simd.h"

namespace xray::render
{
using namespace gvk::simd;

// r4_rendertarget_phase_water_ripple.cpp. A replaced bake means a different level, and the sim's
// accumulator, step clock and priming flag all belong to the old one.
extern void da_water_ripple_reset();
// The visor keeps a field of its own with the same second-load hazard: it is not recreated
// between levels either, and a mask still streaming with the last level's rain is the same bug.
extern void da_visor_drops_reset();

namespace
{
// The baked water field is NOT a render target: nothing in the frame draws into it. It is a CPU
// bake (Level_load.cpp) handed to the GPU as a plain immutable 2D texture under the name every
// water shader binds, exactly the way the fluid subsystem publishes its jitter and HHGG tables.
//
// The CTexture object is created once and kept for the life of the renderer; only the D3D
// surface under it is made again per bake. That is not tidiness. Compiled shaders hold POINTERS
// to this object in their pass texture lists, so dropping it and asking the registry for it
// again across a level change is precisely the crash that was fixed in the fluid subsystem
// (see the note above CFluidManager::RebindResources).
ref_texture g_field_tex;

// The puddle fill map, baked in the same sweep from the same heights and published beside the
// field under its own name. A separate texture rather than a fifth channel of the field's
// because the readers are different - the terrain G-buffer shader and the puddle reflection
// overlay bind this one and never touch the water field - and because one channel of R16F is a
// quarter of the bandwidth of the RGBA16F it would otherwise have to sample.
//
// Everything said above about g_field_tex's lifetime applies here word for word: the object is
// made once and only ever handed a new surface.
ref_texture g_fill_tex;

// Running (255) against standing (0) water per field texel, for the season's ice (water.ps): the
// connected sheets Level_load.cpp classified. Same lifetime rules as the two above.
constexpr pcstr water_class_name = "$user$water_class";
ref_texture g_class_tex;

// The map the surfaces were built from (env::WaterMap::revision), 0 for the placeholder.
u32 g_revision{};

constexpr size_t field_dim = size_t(env::WaterMap::dim);
constexpr size_t field_texels = field_dim * field_dim;

// A fresh immutable surface handed to the same CTexture. Immutable rather than a dynamic one we
// map every load: the field is written once per level and read for the whole of it, so there is
// nothing for a mapped resource to buy and one less way for a partial write to be seen.
void publish(u32 dim, const u16* texels)
{
    gvk::Texture2DDesc desc{};
    desc.Width = dim;
    desc.Height = dim;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    // R = surface world Y, G = coverage, B = bed world Y, A = metres to the nearest bank.
    // The contract is da_water_field.h; changing the order here breaks every water shader.
    desc.Format = gvk::FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;

    gvk::SubresourceData init{};
    init.pSysMem = texels;
    init.SysMemPitch = u32(dim * 4 * sizeof(u16));

    gvk::Texture2D* surface = nullptr;
    CHK_DX(HW.pDevice->CreateTexture2D(&desc, &init, &surface));
    if (!surface)
        return;

    if (!g_field_tex)
        g_field_tex = RImplementation.Resources->_CreateTexture(r2_RT_water_field);
    g_field_tex->surface_set(surface);
    _RELEASE(surface);
}

// The fill map's surface. Single channel, half float: the stored value is 0..1 of
// env::WaterMap::fill_depth, and a millimetre of standing water is far below what fp16
// loses over that range.
void publish_fill(u32 dim, const u16* texels)
{
    gvk::Texture2DDesc desc{};
    desc.Width = dim;
    desc.Height = dim;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;

    gvk::SubresourceData init{};
    init.pSysMem = texels;
    init.SysMemPitch = u32(dim * sizeof(u16));

    gvk::Texture2D* surface = nullptr;
    CHK_DX(HW.pDevice->CreateTexture2D(&desc, &init, &surface));
    if (!surface)
        return;

    if (!g_fill_tex)
        g_fill_tex = RImplementation.Resources->_CreateTexture(r2_RT_puddle_fill);
    g_fill_tex->surface_set(surface);
    _RELEASE(surface);
}

// The water class surface: one byte per field texel, 255 = running water.
void publish_class(u32 dim, const u8* texels)
{
    gvk::Texture2DDesc desc{};
    desc.Width = dim;
    desc.Height = dim;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;

    gvk::SubresourceData init{};
    init.pSysMem = texels;
    init.SysMemPitch = u32(dim);

    gvk::Texture2D* surface = nullptr;
    CHK_DX(HW.pDevice->CreateTexture2D(&desc, &init, &surface));
    if (!surface)
        return;

    if (!g_class_tex)
        g_class_tex = RImplementation.Resources->_CreateTexture(water_class_name);
    g_class_tex->surface_set(surface);
    _RELEASE(surface);
}

void publish_placeholder()
{
    const u16 zero[4]{};
    publish(1, zero);
    publish_fill(1, zero);
    const u8 standing = 0;
    publish_class(1, &standing);
    g_revision = 0;
}

// Does the named texture still own a surface. A level change unloads every texture the resource
// manager holds, and a $user$ one has no file to reload itself from - it comes back empty and
// stays that way unless somebody hands it a new surface.
bool has_surface(const ref_texture& tex)
{
    if (!tex)
        return false;
    gvk::Resource* s = tex->surface_get(); // AddRefs
    if (!s)
        return false;
    _RELEASE(s);
    return true;
}
} // namespace

// Called at renderer create, before any level exists. Both names MUST resolve from the very first
// frame and on levels that have no water at all: an SRV slot that no pass fills keeps whatever
// the previous draw bound there, and the water shaders sample this one unconditionally
// (da_water_map2.w only tells them whether to believe what comes back).
void da_water_field_create_placeholder()
{
    // The map is the level's, not the targets': it stays when they are made again.
    if (!has_surface(g_field_tex))
        publish_placeholder();
}

void da_water_field_release()
{
    g_field_tex = nullptr;
    g_fill_tex = nullptr;
    g_class_tex = nullptr;
    g_revision = 0;
}

// Once per frame, early.
void da_water_field_update()
{
    const env::WaterMap& map = *env::frame().water.map;
    if (has_surface(g_field_tex) && has_surface(g_fill_tex) && has_surface(g_class_tex) && map.revision == g_revision)
        return;

    if (!map.Valid())
    {
        publish_placeholder();
        da_water_ripple_reset();
        da_visor_drops_reset();
        return;
    }

    // 8 MB of scratch for the duration of one upload, once per level. Converted a texel at a
    // time rather than through a float staging copy: the staging array would be 16 MB more of
    // the same work.
    xr_vector<u16> packed(field_texels * 4);
    xr_vector<u16> fill(field_texels);
    const auto store = [](u16* to, __m128 values) {
        const __m128i halves = FloatsToHalves(values);
        _mm_storel_epi64(reinterpret_cast<__m128i*>(to), _mm_packs_epi32(halves, halves));
    };
    static_assert(field_texels % 4 == 0);
    for (size_t i = 0; i < field_texels; i += 4)
        store(&fill[i], _mm_loadu_ps(&map.fill[i]));
    for (size_t i = 0; i < field_texels; ++i)
    {
        const env::WaterMap::Texel& t = map.texels[i];
        // Heights are zeroed where there is no coverage instead of carried through: the shader
        // reads them only behind the coverage test, and a defined zero cannot decode to a NaN.
        // The distance to the bank is written on dry texels too - that is what makes it readable
        // from both sides of the shoreline.
        store(&packed[i * 4], t.mask ? _mm_setr_ps(t.surface, 1.f, t.bed, t.shore) : _mm_setr_ps(0.f, 0.f, 0.f, t.shore));
    }

    publish(u32(field_dim), packed.data());
    publish_fill(u32(field_dim), fill.data());
    publish_class(u32(field_dim), map.flow.data());
    g_revision = map.revision;

    // The bake changed, so the level did. This is the only place in the renderer that notices,
    // and the ripple pair is not recreated between levels: without this the new level starts
    // with the old one's heights still ringing in it.
    da_water_ripple_reset();
    da_visor_drops_reset();
}
} // namespace xray::render
