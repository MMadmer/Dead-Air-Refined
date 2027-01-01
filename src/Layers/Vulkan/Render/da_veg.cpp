// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The vegetation core (docs/dead-air/TREES.md, SHRUBS.md).
//
// Level load: one census of the stock models (every FLOD of tree parts under the sector hierarchies, keyed from
// level.geom), then the level's plants (da_trees.cpp) take the models their data names, make their own and detach the
// replaced FLODs. Per frame (render thread, before the G-buffer): the season tables when the day moves, the plants by a
// grid walk with frustum and occlusion tests (the view near to far, the sun cascades by their reach, the rain map), each
// choosing its level; the bushes' axes bent once (one compute pass); the G-buffer and each shadow map draw the models'
// meshes instanced, the vertex shaders reading the frame's records.

#include "stdafx.h"
#include "da_veg.h"
#include "da_texload.h"
#include "da_hzb.h"
#include "da_veg_internal.h"
#include "da_wind_local.h"
#include "da_reeds.h"
#include "da_grass_data.h"
#include "da_temporal.h"
#include "FTreeVisual.h"
#include "FHierrarhyVisual.h"
#include "FLOD.h"
#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "ResourceManager.h"
#include "xrRender_console.h"
#include "r__sector.h"
#include "xrEngine/da_season.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Common/LevelStructure.hpp"
#include "xrCommon/xr_hash_map.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Render/FrameAPI.h"

// The wind field's maths, shared with the vertex shaders (one file, two compilers).
#include "../../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"

#include "xrCore/Threading/ParallelFor.hpp"

#include "Layers/Vulkan/Core/gvk_simd.h"
#include <atomic>
#include <bit>
#include <unordered_map>

namespace xray::render
{
namespace
{
using namespace da_veg;
using namespace gvk::simd;

// A compute pass: the bushes' bends (r3\da_tree_mesh_bend.cs), the view's cut (r3\da_tree_mesh_cut.cs).
class CBlender_da_shrub_compute : public IBlender
{
    pcstr m_cs;

public:
    CBlender_da_shrub_compute(pcstr cs) : m_cs(cs) {}
    LPCSTR getComment() override { return "INTERNAL: vegetation, compute"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass(m_cs);
        C.r_End();
    }
};

// The draws: the G-buffer pass (stencil like every deferred surface, two-sided) and the shadow maps (depth, with a
// pixel shader where the element is cut out of its quad).
class CBlender_da_shrub : public IBlender
{
    pcstr m_vs, m_ps;
    bool m_shadow;

public:
    CBlender_da_shrub(pcstr vs, pcstr ps, bool shadow) : m_vs(vs), m_ps(ps), m_shadow(shadow) {}
    LPCSTR getComment() override { return "INTERNAL: vegetation"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        if (m_shadow)
            C.r_Pass(m_vs, m_ps, FALSE, TRUE, TRUE, FALSE);
        else
        {
            C.r_Pass(m_vs, m_ps, FALSE, TRUE, TRUE);
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(0x01);
        }
        // The leaf and bark texture arrays (tools/shrubs/textures); a shader binds the ones it declares.
        C.r_Texture("s_shrub_leaf_d", g_plant_textures->leaf.c_str());
        C.r_Texture("s_shrub_leaf_n", g_plant_textures->leaf_relief.c_str());
        C.r_Texture("s_shrub_bark_d", g_plant_textures->bark.c_str());
        C.r_Texture("s_shrub_bark_n", g_plant_textures->bark_relief.c_str());
        // The sky's light on the snow the plants bear (r3\da_shrub_snow.h).
        C.r_Texture("env_s0", r2_T_envs0);
        C.r_Texture("env_s1", r2_T_envs1);
        C.r_SamplerState("smp_base");
        // (The leaves' cut-out asks the isotropic level of detail through it: r3\da_shrub_leaf_ps.h.)
        C.r_SamplerState("smp_linear");
        C.r_SamplerState("smp_rtlinear");
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.r_End();
    }
};

// ======================================================================================================
// Data
// ======================================================================================================
struct PlantShadows
{
    float lowest_sun, tree_length, bush_length, sun_edge, downhill, downhill_spare, around, lamp_size_hold;
    u32 lamp_forgotten;

    void Read(const Tuning::Section& in)
    {
        in(lowest_sun, "lowest_sun", 0.001f, 1.f);
        in(tree_length, "tree_length");
        in(bush_length, "bush_length");
        in(sun_edge, "sun_edge");
        in(downhill, "downhill");
        in(downhill_spare, "downhill_spare");
        in(around, "around");
        in(lamp_size_hold, "lamp_size_hold", 1.f);
        in(lamp_forgotten, "lamp_forgotten");
    }
};
const Tuning::Table<PlantShadows> g_plant_shadows{"engine_plants_shadows"};

struct PlantSnow
{
    float settled, old;

    void Read(const Tuning::Section& in)
    {
        in(settled, "settled");
        in(old, "old");
    }
};
const Tuning::Table<PlantSnow> g_plant_snow{"engine_plants_snow"};

// What a silent section of a species says.
struct SilentSpecies
{
    std::array<float, 2> height, autumn_order, bark_zone;
    std::array<float, 4> autumn_mix;
    Fvector2 underside, jitter;
    float spread_days, autumn_spread, translucency, gloss, flutter, petals, twig_gloss, young_relief;

    void Read(const Tuning::Section& in)
    {
        in(height, "height");
        in(autumn_order, "autumn_order");
        in(bark_zone, "bark_zone");
        in(autumn_mix, "autumn_mix");
        in(underside, "underside");
        in(jitter, "jitter");
        in(spread_days, "spread_days");
        in(autumn_spread, "autumn_spread");
        in(translucency, "translucency");
        in(gloss, "gloss");
        in(flutter, "flutter");
        in(petals, "petals");
        in(twig_gloss, "twig_gloss");
        in(young_relief, "young_relief");
    }
};
const Tuning::Table<SilentSpecies> g_silent_species{"engine_plants_species"};

// ======================================================================================================
// State
// ======================================================================================================
// A shadowed local light of the frame, its side for the meshes and its texel.
struct LightDraw
{
    const void* key{};
    Fvector to_light{};
    float texel{};
};

// The map size a light's plants pick their levels by (da_veg_lights_prepare): the light's own, held until it moves past
// PlantShadows::lamp_size_hold either way, so a map that breathes from frame to frame does not switch the plants' levels with it.
struct LightSize
{
    const void* key{};
    u32 size{}, frame{};
};

struct State
{
    bool gpu{}, failed{};
    u32 preset{2};
    Census census;
    ref_shader s_bend;
    GpuBuffer inst_b, tables_b;
    // The bushes' bends (r3\da_tree_mesh_bend.cs): the records of this frame's, then the nearest bushes' a frame back
    // (bend_cap and bend_prev_cap of each: grown in Calculate only - the cascades' tasks bind the buffer from then on -,
    // never to fail twice on a level); the frame's records and those with one a frame back; the jobs (four words: the
    // bush's record, its first axis, up to kBendRun axes); bend_ready: they are to be written (da_veg_bend).
    GpuBuffer bend_b, bend_jobs_b;
    xr_vector<u32> bend_jobs;
    u32 bend_n{}, bend_prev_n{}, bend_cap{}, bend_prev_cap{};
    bool bend_failed{}, bend_ready{};
    // The frustum of the view (world planes, outward) for its cut.
    Fvector4 cut_planes[6]{};
    Latch latch;
    Fvector4 tables[kTabTotal]{};
    float tab_day{-1000.f};
    bool tab_upload{};
    // The frame: the records of its instances and whose they are.
    u32 records{};
    xr_vector<u8> inst_records;
    xr_vector<u32> rec_inst;
    xr_vector<LightDraw> lights;
    xr_vector<LightSize> light_sizes;
    // The frame the list is of; the stats count the shadowed lights offered and those near enough.
    u32 lights_frame = u32(-1), lights_offered{}, lights_near{};
    double clock{}; // the shaders' wrapped clock, s
    // The sun cascades that asked for the vegetation before this frame's build (the frame is built before the sun task
    // starts: anything but 0 is a broken order).
    std::atomic<u32> stale_passes{};
};
State g;
// The time the render thread waits for the frame's pick (da_veg_frame_prepare; r__gpu_log veg_wait: the share of the
// pick the render thread pays).
std::atomic<u64> g_wait_ticks{};
std::atomic<u32> g_wait_frames{};

bool plants_on() { return plants().active && plants().detached; }

// One stretch of the plants' frame work on the CPU, into its r__gpu_log field.
struct CpuSpan
{
    const u64 t0 = CPU::QPC();
    ~CpuSpan() { plants().cpu_ticks.fetch_add(CPU::QPC() - t0, std::memory_order_relaxed); }
};
} // namespace

// ======================================================================================================
// Services
// ======================================================================================================
namespace da_veg
{
bool make_buffer(GpuBuffer& b, u32 bytes, const void* init, bool uav, bool srv, u32 misc, pcstr name, u32 bind)
{
    b.release();
    gvk::BufferDesc desc{};
    desc.ByteWidth = std::max((bytes + 15) & ~15u, 16u);
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = bind | (srv ? gvk::BIND_SHADER_RESOURCE : 0u) | (uav ? gvk::BIND_UNORDERED_ACCESS : 0u);
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS | misc;
    xr_vector<u8> padded;
    gvk::SubresourceData data{};
    data.pSysMem = init;
    if (init && bytes != desc.ByteWidth)
    {
        padded.assign(desc.ByteWidth, 0);
        memcpy(padded.data(), init, bytes);
        data.pSysMem = padded.data();
    }
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, init ? &data : nullptr, &b.buf)))
        return false;
    if (name)
        b.buf->SetDebugName(name);
    b.bytes = desc.ByteWidth;
    gvk::ShaderResourceViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    view.BufferEx.NumElements = desc.ByteWidth / 4;
    if (srv && gvk::Failed(HW.pDevice->CreateShaderResourceView(b.buf, &view, &b.srv)))
        return false;
    if (!uav)
        return true;
    gvk::UnorderedAccessViewDesc uview{};
    uview.Format = gvk::FORMAT_R32_TYPELESS;
    uview.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
    uview.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
    uview.Buffer.NumElements = desc.ByteWidth / 4;
    return gvk::Succeeded(HW.pDevice->CreateUnorderedAccessView(b.buf, &uview, &b.uav));
}

const Latch& latch() { return g.latch; }

float smoothstep(float a, float b, float x)
{
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float box_distance(const Fbox& b, const Fvector& p)
{
    const float dx = std::max({b.vMin.x - p.x, 0.f, p.x - b.vMax.x}), dy = std::max({b.vMin.y - p.y, 0.f, p.y - b.vMax.y});
    const float dz = std::max({b.vMin.z - p.z, 0.f, p.z - b.vMax.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

u32 f16(float v) { return FloatToHalf(v); }

u32 h2(float a, float b)
{
    const __m128i halves = FloatsToHalves(_mm_setr_ps(a, b, 0.f, 0.f));
    return u32(_mm_cvtsi128_si32(_mm_packs_epi32(halves, halves)));
}

u32 oct(const vec::V3& n)
{
    const float l1 = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    float px = l1 > 0.f ? n.x / l1 : 0.f, pz = l1 > 0.f ? n.z / l1 : 0.f;
    if (n.y < 0.f)
    {
        const float ox = (1.f - std::abs(pz)) * (px >= 0.f ? 1.f : -1.f);
        const float oz = (1.f - std::abs(px)) * (pz >= 0.f ? 1.f : -1.f);
        px = ox;
        pz = oz;
    }
    return sn16(px) | (sn16(pz) << 16);
}

u32 hash32(u32 x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

u32 pos_hash(const Fvector& p)
{
    return hash32(u32(iFloor(p.x * 10.f)) * 73856093u ^ u32(iFloor(p.z * 10.f)) * 19349663u ^ u32(iFloor(p.y * 10.f)) * 83492791u);
}

void base_texture(pcstr shader, string_path& out)
{
    out[0] = 0;
    pcstr slash = shader ? strchr(shader, '/') : nullptr;
    if (!slash)
        return;
    xr_strcpy(out, slash + 1);
    if (pstr comma = strchr(out, ','))
        *comma = 0;
}

// ---- Species ----
void read_float(const CInifile::Sect& s, pcstr key, float& out)
{
    if (pcstr v = da_ini_value(s, key))
        out = float(atof(v));
}

void read_floats(const CInifile::Sect& s, pcstr key, float* out, u32 n)
{
    pcstr v = da_ini_value(s, key);
    if (!v)
        return;
    string64 item;
    const u32 count = _GetItemCount(v);
    for (u32 i = 0; i < n && count; ++i)
        out[i] = float(atof(_GetItem(v, std::min(i, count - 1), item)));
}

namespace
{
constexpr pcstr kKeyNames[skCount] = {"leaf_out", "leaf_grow", "autumn", "fallen", "bloom", "bloom_stage", "fruit", "ripe",
    "catkin", "catkin_grow", "autumn_spread", "fruit_keep"};
constexpr pcstr kColourNames[scCount] = {"c_young", "c_summer", "c_autumn_a", "c_autumn_b", "c_dead", "c_under", "c_bark",
    "c_twig", "c_petal", "c_centre", "c_fruit_unripe", "c_fruit_ripe", "c_catkin"};

// A named value of a drawing key (its index in names), or the number written.
float named(pcstr v, std::initializer_list<pcstr> names)
{
    v = skip_space(v);
    u32 i = 0;
    for (pcstr n : names)
    {
        if (!xr_strnicmp(v, n, xr_strlen(n)))
            return float(i);
        ++i;
    }
    return float(atof(v));
}

void read_named(const CInifile::Sect& s, pcstr key, float& out, std::initializer_list<pcstr> names)
{
    if (pcstr v = da_ini_value(s, key))
        out = named(v, names);
}

// Of a species whose section has no curve of them.
struct SilentColours
{
    Fvector3 colours[scCount];

    void Read(const Tuning::Section& in)
    {
        for (u32 c = 0; c < scCount; ++c)
            in(colours[c], kColourNames[c]);
    }
};
const Tuning::Table<SilentColours> g_silent_colours{"engine_plants_colours"};

float curve_or(const DaSeasonCurve& c, float day, float fallback) { return c.n ? c.at(day) : fallback; }

Fvector3 colour_or(const DaColourCurve& c, float day, const Fvector3& fallback)
{
    if (c.empty())
        return fallback;
    Fvector3 v = c.at(day);
    v.set(std::max(v.x, 0.f), std::max(v.y, 0.f), std::max(v.z, 0.f));
    return v;
}
} // namespace

void parse_species(const CInifile::Sect& s, Species& sp, u32 (*class_bits)(pcstr list))
{
    sp.used = true;
    const SilentSpecies& silent = *g_silent_species;
    std::ranges::copy(silent.height, sp.height);
    std::ranges::copy(silent.autumn_order, sp.autumn_order);
    std::ranges::copy(silent.bark_zone, sp.bark_zone);
    std::ranges::copy(silent.autumn_mix, sp.autumn_mix);
    sp.under_light = silent.underside.x;
    sp.under_blue = silent.underside.y;
    sp.jitter_value = silent.jitter.x;
    sp.jitter_hue = silent.jitter.y;
    sp.spread_days = silent.spread_days;
    sp.translucency = silent.translucency;
    sp.gloss = silent.gloss;
    sp.flutter = silent.flutter;
    sp.petals = silent.petals;
    sp.twig_gloss = silent.twig_gloss;
    sp.young_relief = silent.young_relief;
    read_floats(s, "height", sp.height, 2);
    read_float(s, "dead", sp.dead);
    read_float(s, "spread_days", sp.spread_days);
    if (pcstr v = da_ini_value(s, "classes"); v && class_bits)
        sp.classes = class_bits(v);
    // (A name the list does not hold, an older file's spray among them, reads as a simple leaf.)
    float kind = 0.f;
    read_named(s, "leaf_kind", kind, {"simple", "compound", "needle"});
    sp.leaf_kind = LeafKind(std::min(u32(std::max(kind, 0.f)), u32(lkNeedles)));
    if (pcstr v = da_ini_value(s, "bloom_place"))
        sp.bloom_tip = !strstr(v, "axil") && !strstr(v, "old");
    read_float(s, "bloom_share", sp.bloom_share);
    read_float(s, "bloom_m2", sp.bloom_m2);
    read_float(s, "bloom_size", sp.bloom_size);
    read_float(s, "bloom_floret", sp.bloom_floret);
    read_float(s, "bloom_width", sp.bloom_width);
    read_float(s, "bloom_from", sp.bloom_from);
    read_float(s, "bloom_droop", sp.bloom_droop);
    read_float(s, "fruit_size", sp.fruit_size);
    read_float(s, "catkin_share", sp.catkin_share);
    read_float(s, "catkin_m2", sp.catkin_m2);
    read_float(s, "catkin_len", sp.catkin_len);
    read_float(s, "catkin_droop", sp.catkin_droop);
    read_floats(s, "autumn_order", sp.autumn_order, 2);
    if (pcstr v = da_ini_value(s, "autumn_inside"))
        sp.autumn_order[1] = atof(v) > 0.5 ? 0.5f : -0.5f;
    read_float(s, "translucency", sp.translucency);
    read_float(s, "gloss", sp.gloss);
    read_float(s, "flutter", sp.flutter);
    read_floats(s, "underside", &sp.under_light, 2);
    read_floats(s, "jitter", &sp.jitter_value, 2);
    read_named(s, "bloom_shape", sp.bloom_shape,
        {"none", "single", "corymb", "umbel", "raceme", "panicle", "pea", "cone", "lacecap"});
    read_float(s, "petals", sp.petals);
    read_named(s, "fruit_shape", sp.fruit_shape,
        {"none", "berry", "hip", "drupe", "pome", "nut", "capsule", "cone", "pod", "cotton", "aggregate"});
    read_float(s, "fruits", sp.fruits);
    read_named(s, "catkin_shape", sp.catkin_shape, {"none", "hanging", "upright"});
    read_float(s, "twig_gloss", sp.twig_gloss);
    read_float(s, "evergreen", sp.evergreen);
    read_floats(s, "autumn_mix", sp.autumn_mix, 4);
    read_floats(s, "leaf_tex", sp.leaf_tex, 2);
    read_float(s, "bark_tex", sp.bark_tex);
    read_float(s, "lichen", sp.lichen);
    read_float(s, "leaf_cover", sp.leaf_cover);
    sp.leaf_cover = std::clamp(sp.leaf_cover, 0.f, 1.f);
    read_float(s, "young_relief", sp.young_relief);
    read_floats(s, "bark_tint", sp.bark_tint, 3);
    read_float(s, "bark_contrast", sp.bark_contrast);
    read_floats(s, "prickle_colour", sp.prickle_colour, 3);
    read_float(s, "bark_scale", sp.bark_scale);
    sp.bark_scale = std::clamp(sp.bark_scale, 0.25f, 12.f);
    read_floats(s, "twig_blush", sp.twig_blush, 4);
    // The trees' bark zones: the upper bark's layer and where it takes over.
    read_float(s, "bark_tex_upper", sp.bark_tex_upper);
    read_floats(s, "bark_zone", sp.bark_zone, 2);
    if (pcstr v = da_ini_value(s, "bark_zone_mode"))
        sp.bark_zone_age = strstr(v, "age") ? 1.f : (strstr(v, "share") ? 2.f : 0.f);
    if (pcstr v = da_ini_value(s, "bark_zone_order"); v && strstr(v, "ridges"))
        sp.bark_zone_age += 4.f;
    read_float(s, "marcescent", sp.marcescent);
    sp.marcescent = std::clamp(sp.marcescent, 0.f, 1.f);
    read_float(s, "bark_scale_upper", sp.bark_scale_upper);
    read_float(s, "twig_r", sp.twig_r);
    sp.twig_r = std::clamp(sp.twig_r, 0.f, 0.1f);
    read_float(s, "crop_spread", sp.crop_spread);
    sp.crop_spread = std::clamp(sp.crop_spread, 0.f, 0.95f);
    for (u32 k = 0; k < skCount; ++k)
        if (pcstr v = da_ini_value(s, kKeyNames[k]))
            da_parse_curve(v, sp.keys[k]);
    for (u32 c = 0; c < scCount; ++c)
        if (pcstr v = da_ini_value(s, kColourNames[c]))
            da_parse_colour_curve(v, sp.colours[c]);
}

void read_models(const CInifile::Sect& sect, pcstr key, pcstr folder, pcstr species, xr_vector<shared_str>& out)
{
    pcstr list = da_ini_value(sect, key);
    if (!list)
        return;
    string256 item;
    for (u32 k = 0, n = _GetItemCount(list); k < n; ++k)
        if (pcstr v = skip_space(_GetItem(list, k, item)); *v)
        {
            string_path name, file;
            xr_sprintf(name, "%s" DELIMITER "%s", folder, v);
            xr_sprintf(file, "da" DELIMITER "%s", name);
            const size_t len = xr_strlen(v);
            if (len > 4 && !xr_stricmp(v + len - 4, ".st9") && out.size() < 32 && FS.exist("$game_meshes$", file))
                out.emplace_back(name);
            else
                Msg("! [vegetation] data: species %s names the model %s, which is no .st9 of meshes\\da\\%s", species, v, folder);
        }
}

void parse_community(const CInifile::Sect& s, Community& c, u32 max_species, s32 (*by_name)(pcstr name))
{
    pcstr list = da_ini_value(s, "species");
    if (!list)
        return;
    const u32 cap = std::min<u32>(max_species, u32(std::size(c.species)));
    string256 item;
    float total = 0.f;
    for (u32 i = 0, n = _GetItemCount(list); i < n && c.count < cap; ++i)
    {
        _GetItem(list, i, item);
        pstr colon = strchr(item, ':');
        if (!colon)
            continue;
        *colon = 0;
        const s32 sp = by_name(skip_space(item));
        const float share = std::max(float(atof(colon + 1)), 0.f);
        if (sp < 0 || share <= 0.f)
            continue;
        c.species[c.count] = u8(sp);
        c.share[c.count] = share;
        total += share;
        ++c.count;
    }
    for (u32 i = 0; i < c.count; ++i)
        c.share[i] /= total;
    c.used = c.count > 0;
}

// What a leaf is drawn on (docs/dead-air/TREES.md, "The card of a leaf"): by the layer of its picture, the corners of a
// near leaf's card and of a far one's, across the leaf and along it from its base, and what makes a card as large as the
// leaf on it.
struct LeafCards
{
    struct Card
    {
        u32 layer;
        float near_fits, far_fits;
        Fvector2 near_corners[4], far_corners[3];
    };
    xr_vector<Card> cards;
    void Read(const Tuning::Section& in)
    {
        in.each<std::array<float, 17>>([this](pcstr, const std::array<float, 17>& line) {
            Card& card = cards.emplace_back(Card{u32(line[0]), line[1], line[2]});
            for (u32 c = 0; c < 4; ++c)
                card.near_corners[c].set(line[3 + c * 2], line[4 + c * 2]);
            for (u32 c = 0; c < 3; ++c)
                card.far_corners[c].set(line[11 + c * 2], line[12 + c * 2]);
        });
    }
};
const Tuning::Table<LeafCards> g_leaf_cards{"engine_leaf_cards"};

void fill_cards(Fvector4* rows)
{
    const auto fill = [rows](const LeafCards::Card& card) {
        Fvector4* r = rows + card.layer * kCardF4;
        const auto& n = card.near_corners;
        const auto& f = card.far_corners;
        r[0].set(n[0].x, n[0].y, n[1].x, n[1].y);
        r[1].set(n[2].x, n[2].y, n[3].x, n[3].y);
        r[2].set(f[0].x, f[0].y, f[1].x, f[1].y);
        r[3].set(f[2].x, f[2].y, card.near_fits, card.far_fits);
    };
    // (A picture without a card of its own: its whole square, as large as the species' leaves take of it.)
    for (u32 layer = 0; layer < kLeafLayers; ++layer)
        fill({layer, 0.f, 0.f, {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}}, {{-0.5f, 0.f}, {1.5f, 0.f}, {0.5f, 2.f}}});
    for (const LeafCards::Card& card : g_leaf_cards->cards)
        if (card.layer < kLeafLayers)
            fill(card);
}

void fill_profile(const Species& S, Fvector4* r)
{
    r[0].set(S.translucency, S.gloss, S.flutter, float(S.leaf_kind));
    r[1].set(S.under_light, S.under_blue, S.jitter_value, S.jitter_hue);
    r[2].set(S.bloom_shape, S.petals, S.fruit_shape, S.fruits);
    r[3].set(S.catkin_shape, S.spread_days, S.twig_gloss, S.crop_spread);
    r[4].set(S.autumn_mix[0], S.autumn_mix[1], S.autumn_mix[2], S.autumn_mix[3]);
    r[5].set(S.leaf_tex[0], S.leaf_tex[1], S.bark_tex, S.lichen);
    r[6].set(S.marcescent, S.young_relief, S.bark_scale_upper > 0.f ? std::clamp(S.bark_scale_upper, 0.25f, 12.f) : S.bark_scale,
        S.leaf_cover);
    r[7].set(S.bark_tint[0], S.bark_tint[1], S.bark_tint[2], S.bark_contrast);
    r[8].set(S.prickle_colour[0], S.prickle_colour[1], S.prickle_colour[2], S.bark_scale);
    r[9].set(S.twig_blush[0], S.twig_blush[1], S.twig_blush[2], S.twig_blush[3]);
    r[10].set(0.f, 0.f, 0.f, S.twig_r);
    r[11].set(S.bark_tex_upper, S.bark_zone[0], S.bark_zone[1], S.bark_zone_age);
}

void fill_season(const Species& S, float day, Fvector4* r, float lead)
{
    const auto k = [&S, day](SeasonKey key, float lo, float hi, float fallback) {
        return std::clamp(curve_or(S.keys[key], day, fallback), lo, hi);
    };
    r[0].set(k(skLeafOut, 0.f, 1.f, 1.f), k(skLeafGrow, 0.f, 1.f, 1.f), k(skAutumn, 0.f, 1.f, 0.f), k(skFallen, 0.f, 1.f, 0.f));
    r[1].set(k(skBloom, 0.f, 1.f, 0.f), k(skBloomStage, 0.f, 2.f, 0.f), k(skFruit, 0.f, 1.f, 0.f), k(skRipe, 0.f, 2.f, 0.f));
    r[2].set(k(skCatkin, 0.f, 3.f, 0.f), k(skCatkinLen, 0.f, 1.f, 1.f), k(skAutumnSpread, 0.02f, 1.f, g_silent_species->autumn_spread),
        k(skFruitKeep, 0.f, 1.f, 1.f));
    for (u32 c = 0; c < scCount; ++c)
    {
        const Fvector3 v = colour_or(S.colours[c], day, g_silent_colours->colours[c]);
        r[3 + c].set(v.x, v.y, v.z, 0.f);
    }
    // A bloom element is the larger of the flower and the fruit (da_trees.cpp build_meshes); each draws at its own
    // size (m), kept beside its colour: the petals' w the flower's, the unripe fruit's w the fruit group's.
    r[3 + scPetal].w = S.bloom_size;
    r[3 + scCentre].w = S.bloom_size > 0.f ? S.bloom_floret / S.bloom_size : 0.f;
    r[3 + scFruitRipe].w = S.bloom_width;
    r[3 + scFruitUnripe].w = S.fruit_size;
    // A young tree's spring: the leaf out, the leaves' growth and the fallen share `lead` days on (the curves wrap round
    // the year) while that day has more leaves on than today - in spring; in autumn today's (the old trees' dates).
    const auto on = [&S](float d) {
        return std::clamp(curve_or(S.keys[skLeafOut], d, 1.f), 0.f, 1.f) * (1.f - std::clamp(curve_or(S.keys[skFallen], d, 0.f), 0.f, 1.f));
    };
    const float d = lead > 0.f && on(day + lead) > on(day) + 1e-4f ? day + lead : day;
    r[3 + scYoung].w = std::clamp(curve_or(S.keys[skLeafOut], d, 1.f), 0.f, 1.f);
    r[3 + scSummer].w = std::clamp(curve_or(S.keys[skLeafGrow], d, 1.f), 0.f, 1.f);
    r[3 + scAutumnA].w = std::clamp(curve_or(S.keys[skFallen], d, 0.f), 0.f, 1.f);
}

bool leafy(u32 s)
{
    const Fvector4& r0 = g.tables[kTabSeas + s * kSeasF4];
    return r0.x > 0.01f && r0.w < 0.99f;
}

bool blooming(u32 s)
{
    const Fvector4& r1 = g.tables[kTabSeas + s * kSeasF4 + 1];
    const Fvector4& r2 = g.tables[kTabSeas + s * kSeasF4 + 2];
    return r1.x > 0.01f || r1.z > 0.01f || (r2.x > 0.25f && r2.x < 2.99f);
}

void tables_dirty() { g.tab_day = -1000.f; }

float cascade_texel(u32 c) { return da_sun_cascade_size(c) / float(std::max(u32(RImplementation.o.smapsize), 256u)); }

void build_grid(Population& P)
{
    P.cells.clear();
    P.cell_items.clear();
    if (P.instances.empty())
        return;
    Fbox all;
    all.invalidate();
    for (const Instance& I : P.instances)
        all.merge(I.box);
    P.grid_origin.set(all.vMin.x, all.vMin.z);
    P.grid_x = std::max(u32(std::ceil((all.vMax.x - all.vMin.x) / kCell)), 1u);
    P.grid_z = std::max(u32(std::ceil((all.vMax.z - all.vMin.z) / kCell)), 1u);
    xr_vector<u32> cell_of(P.instances.size());
    xr_vector<u32> counts(size_t(P.grid_x) * P.grid_z, 0);
    for (u32 i = 0; i < P.instances.size(); ++i)
    {
        const Fvector& c = P.instances[i].bound.P;
        const u32 cx = std::min(u32(std::max((c.x - P.grid_origin.x) / kCell, 0.f)), P.grid_x - 1);
        const u32 cz = std::min(u32(std::max((c.z - P.grid_origin.y) / kCell, 0.f)), P.grid_z - 1);
        cell_of[i] = cz * P.grid_x + cx;
        ++counts[cell_of[i]];
    }
    P.cells.resize(counts.size());
    u32 at = 0;
    for (u32 c = 0; c < counts.size(); ++c)
    {
        P.cells[c].first = at;
        P.cells[c].count = 0;
        P.cells[c].box.invalidate();
        at += counts[c];
    }
    P.cell_items.resize(P.instances.size());
    float overhang = 0.f;
    for (u32 i = 0; i < P.instances.size(); ++i)
    {
        Cell& c = P.cells[cell_of[i]];
        P.cell_items[c.first + c.count++] = i;
        const Fbox& b = P.instances[i].box;
        c.box.merge(b);
        const float x = P.grid_origin.x + float(cell_of[i] % P.grid_x) * kCell;
        const float z = P.grid_origin.y + float(cell_of[i] / P.grid_x) * kCell;
        overhang = std::max({overhang, x - b.vMin.x, b.vMax.x - (x + kCell), z - b.vMin.z, b.vMax.z - (z + kCell)});
    }
    P.grid_margin = u32(std::ceil(std::max(overhang, 0.f) / kCell));
}

// ---- Census ----
u64 fnv_shader(pcstr shader, u64 h)
{
    string512 sh;
    xr_strcpy(sh, shader ? shader : "");
    for (char* c = sh; *c; ++c)
        *c = char(tolower(u8(*c)));
    return xr_fnv64_bytes(sh, xr_strlen(sh) + 1, h);
}

namespace
{
// The parts' content keys, read back from $level$\level.geom (the GPU buffers keep no CPU copy): every vertex as its
// position in millimetres and its uv wrapped into one tile, every triangle by its three vertex hashes sorted, the part by
// its shader string, its triangle count and the wrapping sum of its triangle hashes - the same model hashes the same
// however xrLC ordered it in a level. The instances of a model share its geometry ranges: each
// distinct range is keyed once.
bool read_part_keys(xr_vector<StockPart>& parts)
{
    IReader* geom = FS.r_open("$level$", "level.geom");
    if (!geom)
        return false;
    // The distinct ranges (vertex buffer, base, count, index buffer, base, triangles, shader) and their parts.
    struct Range
    {
        u32 part;
        xr_vector<u32> same;
    };
    xr_vector<Range> ranges;
    {
        xr_flat_hash_map<u64, u32> by_sig;
        for (u32 i = 0; i < parts.size(); ++i)
        {
            const StockPart& P = parts[i];
            const u32 sig_data[6] = {P.vb, P.vbase, P.vcount, P.ib, P.ibase, P.tris};
            const u64 sig = fnv_shader(P.shader, xr_fnv64_bytes(sig_data, sizeof(sig_data)));
            const auto [it, fresh] = by_sig.try_emplace(sig, u32(ranges.size()));
            if (fresh)
                ranges.push_back(Range{i, {}});
            else
                ranges[it->second].same.push_back(i);
        }
    }
    xr_flat_hash_map<u32, xr_vector<u32>> by_ib, by_vb;
    for (u32 r = 0; r < ranges.size(); ++r)
    {
        by_ib[parts[ranges[r].part].ib].push_back(r);
        by_vb[parts[ranges[r].part].vb].push_back(r);
    }
    xr_vector<xr_vector<u16>> indices(ranges.size());
    if (IReader* fs = geom->open_chunk(fsL_IB))
    {
        const u32 count = fs->r_u32();
        for (u32 b = 0; b < count; ++b)
        {
            const u32 n = fs->r_u32();
            const u16* data = static_cast<const u16*>(fs->r_view(size_t(n) * 2));
            if (!data)
                break;
            if (const auto it = by_ib.find(b); it != by_ib.end())
            {
                for (const u32 r : it->second)
                {
                    const StockPart& P = parts[ranges[r].part];
                    if (size_t(P.ibase) + size_t(P.tris) * 3 <= n)
                        indices[r].assign(data + P.ibase, data + P.ibase + size_t(P.tris) * 3);
                }
            }
        }
        fs->close();
    }
    if (IReader* fs = geom->open_chunk(fsL_VB))
    {
        const u32 count = fs->r_u32();
        constexpr size_t decl_bytes = (gvk::MAX_DECL_LENGTH + 1) * sizeof(VertexElement);
        xr_vector<u64> hv;
        xr_vector<Fvector> pos;
        for (u32 b = 0; b < count; ++b)
        {
            VertexElement dcl[gvk::MAX_DECL_LENGTH + 1];
            fs->peek(dcl, decl_bytes);
            const u32 dcl_len = GetDeclLength(dcl) + 1;
            fs->advance(int(dcl_len * sizeof(VertexElement)));
            const u32 n = fs->r_u32();
            const u32 stride = GetDeclVertexSize(dcl, 0);
            const u8* data = static_cast<const u8*>(fs->r_view(size_t(n) * stride));
            if (!data)
                break;
            if (const auto it = by_vb.find(b); it != by_vb.end())
            {
                int pos_off = -1, tc_off = -1;
                for (u32 e = 0; e + 1 < dcl_len; ++e)
                {
                    if (dcl[e].Usage == gvk::DECLUSAGE_POSITION && dcl[e].Type == gvk::DECLTYPE_FLOAT3)
                        pos_off = dcl[e].Offset;
                    if (dcl[e].Usage == gvk::DECLUSAGE_TEXCOORD && dcl[e].UsageIndex == 0 &&
                        (dcl[e].Type == gvk::DECLTYPE_SHORT4 || dcl[e].Type == gvk::DECLTYPE_SHORT2))
                        tc_off = dcl[e].Offset;
                }
                for (const u32 r : it->second)
                {
                    StockPart& P = parts[ranges[r].part];
                    const xr_vector<u16>& idx = indices[r];
                    if (pos_off < 0 || tc_off < 0 || size_t(P.vbase) + P.vcount > n || idx.empty())
                        continue;
                    hv.resize(P.vcount);
                    pos.resize(P.vcount);
                    P.box.invalidate();
                    for (u32 v = 0; v < P.vcount; ++v)
                    {
                        const u8* rec = data + size_t(P.vbase + v) * stride;
                        Fvector q;
                        memcpy(&q, rec + pos_off, sizeof(q));
                        s16 tc[2];
                        memcpy(tc, rec + tc_off, sizeof(tc));
                        struct
                        {
                            s32 p[3];
                            s16 t[2];
                        } key{{s32(std::floor(double(q.x) * 1000.0 + 0.5)), s32(std::floor(double(q.y) * 1000.0 + 0.5)),
                                  s32(std::floor(double(q.z) * 1000.0 + 0.5))},
                            {s16(((s32(tc[0]) % 2048) + 2048) % 2048), s16(((s32(tc[1]) % 2048) + 2048) % 2048)}};
                        static_assert(sizeof(key) == 16);
                        hv[v] = xr_fnv64_bytes(&key, sizeof(key));
                        pos[v] = q;
                        P.box.modify(q);
                    }
                    u64 sum = 0;
                    P.area = 0.0;
                    for (u32 t = 0; t < P.tris; ++t)
                    {
                        const u16* tri = &idx[size_t(t) * 3];
                        if (tri[0] >= P.vcount || tri[1] >= P.vcount || tri[2] >= P.vcount)
                            continue;
                        u64 h3[3] = {hv[tri[0]], hv[tri[1]], hv[tri[2]]};
                        std::sort(std::begin(h3), std::end(h3));
                        sum += xr_fnv64_bytes(h3, sizeof(h3));
                        Fvector e1, e2, cr;
                        e1.sub(pos[tri[1]], pos[tri[0]]);
                        e2.sub(pos[tri[2]], pos[tri[0]]);
                        cr.crossproduct(e1, e2);
                        P.area += 0.5 * double(cr.magnitude());
                    }
                    u64 h = fnv_shader(P.shader, xr_fnv64_start);
                    h = xr_fnv64_bytes(&P.tris, sizeof(u32), h);
                    P.key = xr_fnv64_bytes(&sum, sizeof(sum), h);
                }
            }
        }
        fs->close();
    }
    FS.r_close(geom);
    // The other instances of each range take its key.
    for (const Range& r : ranges)
        for (const u32 i : r.same)
        {
            parts[i].key = parts[r.part].key;
            parts[i].box = parts[r.part].box;
            parts[i].area = parts[r.part].area;
        }
    return true;
}
} // namespace

Census& census()
{
    Census& C = g.census;
    if (C.done)
        return C;
    C.done = true;
    auto& dsgraph = RImplementation.get_imm_context();
    xr_flat_hash_map<const FTreeVisual*, u32> part_of;
    const auto& names = RImplementation.ShaderNames_dbg;
    const auto walk = [&](auto&& self, FHierrarhyVisual* hierarchy) -> void {
        for (CRenderVisual* child : hierarchy->children)
        {
            if (child->Type == MT_LOD)
            {
                Candidate c;
                c.parent = hierarchy;
                c.flod = child;
                bool trees = true;
                for (CRenderVisual* leaf : static_cast<FHierrarhyVisual*>(child)->children)
                {
                    if (leaf->Type != MT_TREE_ST && leaf->Type != MT_TREE_PM)
                    {
                        trees = false;
                        break;
                    }
                    const FTreeVisual* tree = static_cast<const FTreeVisual*>(leaf);
                    const auto [it, fresh] = part_of.try_emplace(tree, u32(C.parts.size()));
                    if (fresh)
                    {
                        VisualDraw w;
                        if (!tree->window(0, w))
                        {
                            part_of.erase(it);
                            trees = false;
                            break;
                        }
                        StockPart P;
                        P.visual = tree;
                        P.vb = tree->vb_id();
                        P.ib = tree->ib_id();
                        P.vbase = w.base_vertex - tree->p_rm_Vertices->First();
                        P.vcount = w.vertex_count;
                        P.ibase = w.start_index - tree->p_rm_Indices->First();
                        P.tris = w.primitive_count;
                        P.shader = tree->level_shader < names.size() ? names[tree->level_shader].c_str() : nullptr;
                        C.parts.push_back(std::move(P));
                    }
                    c.parts.push_back(it->second);
                }
                if (trees && !c.parts.empty())
                    C.candidates.push_back(std::move(c));
            }
            else if (child->Type == MT_HIERRARHY)
                self(self, static_cast<FHierrarhyVisual*>(child));
        }
    };
    for (u32 s = 0; s < dsgraph.Sectors.size(); ++s)
    {
        CRenderVisual* root = static_cast<CSector*>(dsgraph.Sectors[s])->root();
        if (root && root->Type == MT_HIERRARHY)
            walk(walk, static_cast<FHierrarhyVisual*>(root));
    }
    if (!C.candidates.empty() && !read_part_keys(C.parts))
        C.candidates.clear();
    return C;
}

u64 kind_key(const Census& C, const Candidate& c)
{
    xr_vector<u64> keys;
    for (u32 p : c.parts)
        keys.push_back(C.parts[p].key);
    std::sort(keys.begin(), keys.end());
    return xr_fnv64_bytes(keys.data(), keys.size() * sizeof(u64));
}

u64 family_signature(const Census& C, const Candidate& c, Fbox& box, double& area)
{
    xr_vector<const StockPart*> parts;
    for (u32 p : c.parts)
        parts.push_back(&C.parts[p]);
    std::sort(parts.begin(), parts.end(),
        [](const StockPart* a, const StockPart* b) { return xr_stricmp(a->shader ? a->shader : "", b->shader ? b->shader : "") < 0; });
    u64 sig = xr_fnv64_start;
    box.invalidate();
    area = 0.0;
    for (const StockPart* p : parts)
    {
        sig = fnv_shader(p->shader, sig);
        sig = xr_fnv64_bytes(&p->tris, sizeof(u32), sig);
        box.merge(p->box);
        area += p->area;
    }
    return sig;
}

void parse_families(const CInifile::Sect& sect, std::unordered_multimap<u64, FamilyRow>& out)
{
    for (const CInifile::Item& item : sect.Data)
    {
        if (!item.first.c_str() || !item.second.c_str())
            continue;
        const u64 sig = u64(strtoull(item.first.c_str(), nullptr, 16));
        string256 field;
        pcstr v = item.second.c_str();
        for (u32 i = 0, n = _GetItemCount(v); i < n; ++i)
        {
            _GetItem(v, i, field);
            u64 key{};
            int b[6]{};
            double area = 0.0;
            if (scan(field, hex(key), ':', b[0], ':', b[1], ':', b[2], ':', b[3], ':', b[4], ':', b[5], ':', area) != 8)
                continue;
            FamilyRow f;
            f.kind = key;
            f.box.set(float(b[0]) * 0.001f, float(b[1]) * 0.001f, float(b[2]) * 0.001f, float(b[3]) * 0.001f,
                float(b[4]) * 0.001f, float(b[5]) * 0.001f);
            f.area = area;
            out.emplace(sig, f);
        }
    }
}

float ground_at(float x, float z, float y_top, float span, float fallback, bool skip_trees)
{
    CDB::MODEL* model = g_pWorld->ObjectSpace.GetStaticModel();
    const CDB::TRI* tris = g_pWorld->ObjectSpace.GetStaticTris();
    if (!model || !tris)
        return fallback;
    CDB::COLLIDER xrc;
    xrc.ray_query(0, model, Fvector{x, y_top, z}, Fvector{0.f, -1.f, 0.f}, span);
    const auto not_ground = [](const SGameMtl& material) {
        return std::ranges::any_of(g_plant_sight->not_ground,
            [&](const xr_string& word) { return bool(strstr(material.m_Name.c_str(), word.c_str())); });
    };
    float best = flt_max;
    for (size_t i = 0; i < xrc.r_count(); ++i)
    {
        const CDB::RESULT& r = xrc.r_begin()[i];
        const SGameMtl* m = GMLib.GetMaterialByIdx(u16(tris[r.id].face.material));
        if (m && (m->Flags.test(SGameMtl::flPassable) || (skip_trees && not_ground(*m))))
            continue;
        best = std::min(best, r.range);
    }
    return best < flt_max ? y_top - best : fallback;
}

// ---- The frame ----
namespace
{
thread_local u32 t_frame_run = ~0u;
} // namespace

u32 frame_run() { return t_frame_run; }

bool record_room(const Population& P, u32 i) { return g.records < kMaxInstances || P.frame_slot[i] != ~0u; }

namespace
{
// A record's slot, in the walk's order.
u32 frame_record_alloc(u32 i)
{
    g.rec_inst.push_back(i);
    g.inst_records.resize(g.inst_records.size() + kInstRec);
    return g.records++;
}

// A slot's record: nothing shared but its own bytes, so a worker's job.
// The wind motors' rows of the frame (0 now, 1 a frame back) that may move a tree (r3\da_wind_motors.h
// da_tree_motors_bend_masked: a row past these reaches gives the tree nothing) and whether the field of the local
// sources holds anything about it, as r3\da_shrub_common.h shrub_motors reads them. The reach is taken from the tree's
// bounding sphere grown by its trunk's sway and the canopy a motor's distance is measured from.
u32 motor_mask(const Instance& I, u32 side)
{
    const Latch& L = g.latch;
    const float slack = kSwayMargin * I.bound.R + 0.3f * I.tree_h + 1.8f;
    u32 mask = 0;
    for (u32 r = 0; r < L.wm_n[side]; ++r)
    {
        const float* P = L.wm_pos[side][r / 4][r % 4];
        const float* A = L.wm_par[side][r / 4][r % 4];
        if (P[3] <= 0.f || std::abs(A[0]) <= 0.001f)
            continue;
        const float dx = I.bound.P.x - P[0], dz = I.bound.P.z - P[2];
        float d, reach;
        if (A[3] > 0.5f)
        {
            // A shot's trace: the distance to its segment.
            const float along = std::clamp(dx * A[1] + dz * A[2], 0.f, P[3]);
            d = std::sqrt((dx - A[1] * along) * (dx - A[1] * along) + (dz - A[2] * along) * (dz - A[2] * along));
            reach = 1.2f;
        }
        else
        {
            d = std::sqrt(dx * dx + dz * dz);
            reach = std::max(P[3] + 2.f * std::abs(A[2]), 1.6f);
        }
        if (d - slack <= reach)
            mask |= 1u << r;
    }
    // The shader asks the field at the tree's root, of a bush metres wide at each stalk's own spot (bush_k there), and
    // blends the cells about it.
    const Fvector root{I.row[0][3], I.row[1][3], I.row[2][3]};
    const float stalks = I.tree_h < 4.5f ? root.distance_to_xz(I.bound.P) + I.bound.R : 0.f;
    const bool field = da_wind_local_reaches(root, 2.5f + stalks, side != 0);
    return mask << (8 * side) | (field ? 1u << (16 + side) : 0u);
}

void frame_record_fill(Population& P, u32 i, u32 slot)
{
    const Instance& I = P.instances[i];
    u32 rec[kInstRec / 4]{};
    memcpy(rec, I.row, sizeof(I.row));
    const u32 flags = (I.dead ? kInstDead : 0u) | (I.bush ? 0u : kInstTree) | (I.red ? kInstRed : 0u);
    rec[12] = I.species | (flags << 8) | (u32(u8(I.pheno)) << 16) | (u32(I.lead) << 24);
    rec[13] = P.templates[I.tmpl].axis_first;
    // (Hemi and sun 8 bits each; a tree's ground over its root in centimetres, signed.)
    rec[14] = u8f(I.hemi) | (u8f(I.sun) << 8) | (u32(u16(s16(std::clamp(std::lround(I.ground * 100.f), -32767l, 32767l)))) << 16);
    rec[15] = f16(I.scale) | (u32(I.seed) << 16);
    // The wind at the instance's root now and a frame back (r3\da_shrub_common.h shrub_wind_at, the same maths): the
    // local heading, the pressure and the gust lean - one plant's worth, where every vertex of it evaluated the gust
    // field's noise twice.
    const Latch& L = g.latch;
    const float x = I.row[0][3], z = I.row[2][3];
    const auto wind = [&](const Fvector4& f, u32& w_dir, u32& w_push) {
        const float gust = da_wind_field_gust(x, z, f.x, f.y);
        const float ang = da_wind_dev_angle(da_wind_field_dev(x, z, f.x, f.y), f.z);
        const float sa = std::sin(ang), ca = std::cos(ang);
        w_dir = h2(L.wind_hx * ca - L.wind_hz * sa, L.wind_hx * sa + L.wind_hz * ca);
        w_push = h2(DA_SAT(f.z) * da_wind_field_amp(gust), da_wind_field_lean(gust, f.w));
    };
    wind(L.wind_field, rec[16], rec[17]);
    wind(L.wind_field_prev, rec[18], rec[19]);
    P.record_tail(i, rec + 20);
    // (A bush's bend records: choose_bends.)
    rec[24] = ~0u;
    // (A tree's wind motors: r3\da_shrub_common.h shrub_inst motors.)
    rec[27] = motor_mask(I, 0) | motor_mask(I, 1);
    memcpy(g.inst_records.data() + size_t(slot) * kInstRec, rec, kInstRec);
}
} // namespace

u32 frame_record(Population& P, u32 i)
{
    // A worker's walk: the instance is marked and its items carry its index until the runs merge (build_frame).
    if (frame_run() != ~0u)
    {
        std::atomic_ref<u8>(P.frame_want[i]).store(1, std::memory_order_relaxed);
        return i;
    }
    u32& slot = P.frame_slot[i];
    if (slot != ~0u)
        return slot;
    slot = frame_record_alloc(i);
    frame_record_fill(P, i, slot);
    return slot;
}

} // namespace da_veg

// QA: 0 walks the vegetation on the frame's task alone.
int ps_r__veg_mt = 1;

namespace
{
// How far a shadow of the tallest tree or bush falls at a low sun.
float shadow_reach(const Population& P, bool bush)
{
    const PlantShadows& tuned = *g_plant_shadows;
    const float elev = std::max(g.latch.sun.y, tuned.lowest_sun);
    return std::min(P.max_height[bush] * std::sqrt(1.f - elev * elev) / elev, bush ? tuned.bush_length : tuned.tree_length);
}

// The frame's bends of bush record r at view distance d: its axes' records after the ones before it, its detail and how
// many of its axes turn (r3\da_tree_mesh_bend.h). False: no room, the bush stands at rest.
bool bend_record(const Population& P, u32 r, float d, u32 cap)
{
    const Template& T = P.templates[P.instances[g.rec_inst[r]].tmpl];
    const float detail = std::min(P.bend_detail(g.rec_inst[r], d), float(Template::kAxisLevels));
    const u32 n = detail > 0.f ? T.axes[u32(std::ceil(detail)) - 1] : 0u;
    if (!n)
        return true;
    if (g.bend_n + n > cap || g.bend_jobs.size() / 4 + (n + kBendRun - 1) / kBendRun > kMaxBendJobs)
        return false;
    const u32 words[3] = {g.bend_n, n, std::bit_cast<u32>(detail)};
    memcpy(g.inst_records.data() + size_t(r) * kInstRec + 24 * 4, words, sizeof(words));
    for (u32 a = 0; a < n; a += kBendRun)
        g.bend_jobs.insert(g.bend_jobs.end(), {r, a, std::min(kBendRun, n - a), 0u});
    g.bend_n += n;
    return true;
}

// The frame's bushes bent: the view's within the reach of the deformed motion vectors first (their records a frame back
// go by the same numbers), then every other one a pass draws.
void choose_bends()
{
    const Population& P = plants();
    const Latch& L = g.latch;
    g.bend_jobs.clear();
    g.bend_n = g.bend_prev_n = 0;
    static xr_vector<u8> bent;
    bent.assign(g.records, 0);
    if (L.motion)
    {
        for (const auto& [d, i] : P.view_order)
            if (const u32 r = P.frame_slot[i]; r != ~0u && P.instances[i].bush && d < kBendPrevReach + P.instances[i].bound.R)
            {
                bent[r] = bend_record(P, r, d, kBendPrevMax);
            }
        g.bend_prev_n = g.bend_n;
    }
    for (u32 r = 0; r < g.records; ++r)
        if (const Instance& I = P.instances[g.rec_inst[r]]; I.bush && !bent[r])
            bend_record(P, r, std::max(I.bound.P.distance_to(L.cam) - 0.5f * I.bound.R, 0.f), kBendMax);
}

// Every record the walk can ask for fits: the runs need not know how many the runs before them took. Past that the walk
// goes on one thread, the near instances first to the last slot.
bool walk_fits(const Population& P, bool cascades)
{
    static xr_vector<u8> counted;
    u32 fresh = 0;
    counted.assign(P.instances.size(), 0);
    const auto count = [&](u32 i) {
        if (!counted[i] && P.frame_slot[i] == ~0u)
        {
            counted[i] = 1;
            ++fresh;
        }
    };
    if (cascades)
        for (const Population::Caster& it : P.cascade_order)
            count(it.instance);
    else
        for (const auto& [d, i] : P.view_order)
            count(i);
    return g.records + fresh <= kMaxInstances;
}

void walk_parallel(Population& P, bool cascades)
{
    xr_parallel_for("vegetation: walk", TaskRange<u32>(0, kFrameSinks, 1), [&](const TaskRange<u32>& range) {
        for (u32 k = range.begin(); k != range.end(); ++k)
        {
            const u64 n = cascades ? P.cascade_order.size() : P.view_order.size();
            const size_t first = size_t(n * k / kFrameSinks), last = size_t(n * (k + 1) / kFrameSinks);
            if (first == last)
                continue;
            CpuSpan span;
            t_frame_run = k;
            if (cascades)
                for (size_t q = first; q != last; ++q)
                {
                    const Population::Caster& it = P.cascade_order[q];
                    P.cascade(it.cascade, it.instance, it.share);
                }
            else
                for (size_t q = first; q != last; ++q)
                    P.view(P.view_order[q].second, P.view_order[q].first);
            t_frame_run = ~0u;
        }
    });

    // The slots in the walk's order, as one thread would have given them.
    static xr_vector<u32> fresh;
    fresh.clear();
    const auto take = [&P](u32 i) {
        if (P.frame_want[i] && P.frame_slot[i] == ~0u)
        {
            P.frame_slot[i] = frame_record_alloc(i);
            fresh.push_back(i);
        }
    };
    if (cascades)
        for (const Population::Caster& it : P.cascade_order)
            take(it.instance);
    else
        for (const auto& [d, i] : P.view_order)
            take(i);
    xr_parallel_for("vegetation: records", TaskRange<size_t>(0, fresh.size()), [&P](const TaskRange<size_t>& range) {
        for (size_t q = range.begin(); q != range.end(); ++q)
            frame_record_fill(P, fresh[q], P.frame_slot[fresh[q]]);
    });
    CpuSpan span;
    for (u32 k = 0; k < kFrameSinks; ++k)
        P.merge_run(k);
}

void build_frame()
{
    const Latch& L = g.latch;
    Population& P = plants();
    g.records = 0;
    g.inst_records.clear();
    g.rec_inst.clear();
    CFrustum view;
    view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    {
        CFrustum all;
        all.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_ALL);
        for (u32 k = 0; k < 6; ++k)
            g.cut_planes[k] = k < all.p_count ? Fvector4{all.planes[k].n.x, all.planes[k].n.y, all.planes[k].n.z, all.planes[k].d}
                                              : Fvector4{0.f, 0.f, 0.f, -1e9f};
    }
    const bool mt = ps_r__veg_mt && TaskScheduler->GetWorkersCount() > 1;
    {
        CpuSpan span;
        P.frame_slot.assign(P.instances.size(), ~0u);
        P.frame_want.assign(P.instances.size(), 0);
        // (No sun this frame - night, the static sun: no instance goes into a cascade.)
        P.cascades = RImplementation.sun_cascades_this_frame() ? std::min(P.frame_cascades(), kCascades) : 0;
        // (A cascade that samples its kept map this frame (r__sun_cache_ms) gets no plant: no record, list, bend or cut.)
        P.cascades_drawn = 0;
        for (u32 c = 0; c < P.cascades; ++c)
            if (da_sun_cascade_renders(c))
                P.cascades_drawn |= 1u << c;
        P.frame_begin();
        // The plants' shadows end at one distance in every cascade, by the farthest they cast into: the way of an
        // instance's shadow over the ground, from its foot away from the sun, passes within `edge` of the camera. They
        // fade out over the last band before it (fade_out). A nearer shadow goes into every map it falls on
        // (render_sun::reaches): the maps are fitted to the view and lie ahead of the camera, so a distance round it
        // left the plants of a map's far side without a shadow up to where the next map took over.
        const PlantShadows& tuned = *g_plant_shadows;
        const float elev = std::max(L.sun.y, tuned.lowest_sun);
        const float shadow[2] = {shadow_reach(P, false), shadow_reach(P, true)};
        const float edge = P.cascades_drawn ? tuned.sun_edge * da_sun_cascade_size(P.cascades - 1) : 0.f;
        const float reach_max = std::max(P.reach(), P.cascades_drawn ? edge + std::max(shadow[0], shadow[1]) : 0.f);
        float away_x = -L.sun.x, away_z = -L.sun.z;
        const float away_len = std::sqrt(away_x * away_x + away_z * away_z);
        away_x = away_len > 1e-4f ? away_x / away_len : 0.f;
        away_z = away_len > 1e-4f ? away_z / away_len : 0.f;
        // ... and whose shadow can reach the view: its bound swept along the light over the
        // shadow's length - longer for ground that falls away, with room round it for the filter's reach -
        // lies on the inner side of every plane of the view somewhere. A caster the view's planes turn away shades no
        // pixel and no froxel of the frame (the grass holds its casting tiles the same way: da_grass_blades.cpp).
        // `turn`, radians: into the view turned that far every way - a plane through the eye moves a point no farther
        // than its distance from the eye times the turn.
        const auto casts_into_view = [&](const Instance& I, float turn) {
            const float sweep = tuned.downhill * shadow[I.bush] / std::max(std::sqrt(1.f - elev * elev), 0.05f) + tuned.downhill_spare;
            Fvector end;
            end.mad(I.bound.P, L.sun, -sweep);
            const float r = I.bound.R + tuned.around;
            const float r_from = r + turn * I.bound.P.distance_to(L.cam), r_end = r + turn * end.distance_to(L.cam);
            for (size_t k = 0; k < view.p_count; ++k)
                if (view.planes[k].classify(I.bound.P) > r_from && view.planes[k].classify(end) > r_end)
                    return false;
            return true;
        };
        // A kept cascade's map (render_phase_sun.cpp) is sampled by later views: its plants are the turned view's.
        const float kept_turn = da_sun_maps_kept() ? g_sky_map_sun->turn : 0.f;
        // The view's instances go near to far (their items in that order within each draw): the near crowns' leaves
        // fill the depth buffer first and the alpha-tested leaves behind them fail the early depth test instead of
        // being shaded. They take their instance records before the ones only the cascades see (at the record cap a
        // shadow far out gives way to a plant in view).
        P.view_order.clear();
        P.cascade_order.clear();
        Fbox around;
        around.set(L.cam, L.cam);
        around.grow(reach_max);
        const bool bushes = ps_r__shrubs != 0;
        for_cells(P, around, [&](const Cell& cell) {
            if (box_distance(cell.box, L.cam) > reach_max)
                return;
            u32 test_mask = FRUSTUM_P_LRTB | FRUSTUM_P_FAR;
            const EFC_Visible seen = view.testAABB(&cell.box.vMin.x, test_mask);
            // (A cell wholly inside the view holds its instances' centres there: their spheres are in it too.)
            const bool cell_view = seen != fcvNone, cell_inside = seen == fcvFully;
            const bool any_cascade = P.cascades_drawn != 0;
            for (u32 k = cell.first; k < cell.first + cell.count; ++k)
            {
                const u32 i = P.cell_items[k];
                const Instance& I = P.instances[i];
                if (I.bush && !bushes)
                    continue;
                const float d = std::max(I.bound.P.distance_to(L.cam) - 0.5f * I.bound.R, 0.f);
                if (cell_view && (cell_inside || view.testSphere_dirty(I.bound.P, I.bound.R)) && RImplementation.HOM.visible(I.box))
                    P.view_order.push_back({d, i});
                if (!any_cascade || d >= edge + shadow[I.bush])
                    continue;
                const float ax = L.cam.x - I.bound.P.x, az = L.cam.z - I.bound.P.z;
                const float u = std::clamp(ax * away_x + az * away_z, 0.f, shadow[I.bush]);
                const float gap = std::hypot(ax - away_x * u, az - away_z * u);
                const float share = std::min(fade_out(edge + I.bound.R, gap), fade_out(edge + shadow[I.bush], d));
                if (share <= 0.f)
                    continue;
                // (0 unknown, 1 no, 2 yes: into the view as it is, into the turned one.)
                u32 cast[2] = {0, 0};
                for (u32 c = 0; c < P.cascades; ++c)
                    if ((P.cascades_drawn & (1u << c)) && RImplementation.r_sun.reaches(c, I.bound.P, I.bound.R * kSwayMargin))
                    {
                        const u32 wide = c > 0 && kept_turn > 0.f ? 1 : 0;
                        if (!cast[wide])
                            cast[wide] = casts_into_view(I, wide ? kept_turn : 0.f) ? 2 : 1;
                        if (cast[wide] == 2)
                            P.cascade_order.push_back({c, i, share});
                    }
            }
        });
        std::sort(P.view_order.begin(), P.view_order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        // A cascade's plants from the sun's side on: the map's depth test turns the texels of the ones behind away before
        // their shader runs. A map is the same in any order.
        std::stable_sort(P.cascade_order.begin(), P.cascade_order.end(), [&](const auto& a, const auto& b) {
            if (a.cascade != b.cascade)
                return a.cascade < b.cascade;
            return P.instances[a.instance].bound.P.dotproduct(L.sun) > P.instances[b.instance].bound.P.dotproduct(L.sun);
        });
    }
    if (mt && walk_fits(P, false))
        walk_parallel(P, false);
    else
    {
        CpuSpan span;
        for (const auto& [d, i] : P.view_order)
            if (!P.needs_record(i, d) || record_room(P, i))
                P.view(i, d);
    }
    if (mt && walk_fits(P, true))
        walk_parallel(P, true);
    else
    {
        CpuSpan span;
        for (const Population::Caster& it : P.cascade_order)
            if (record_room(P, it.instance))
                P.cascade(it.cascade, it.instance, it.share);
    }
    CpuSpan span;
    // The rain's occlusion map: the crowns over its square, from above, in a frame that draws them (r3_R_rain.cpp).
    if (const render_rain* map = RImplementation.rain_map_this_frame())
    {
        const Fvector mid = map->square.middle;
        const float half = map->square.half;
        const auto over = [&](const Fvector& p, float r) {
            return std::max(std::abs(p.x - mid.x), std::abs(p.z - mid.z)) <= half + r;
        };
        const bool bushes = ps_r__shrubs != 0;
        Fbox around;
        around.set(mid, mid);
        around.grow(Fvector{half, 1000.f, half});
        for_cells(P, around, [&](const Cell& cell) {
            for (u32 k = cell.first; k < cell.first + cell.count; ++k)
            {
                const u32 i = P.cell_items[k];
                if (P.instances[i].bush && !bushes)
                    continue;
                if (over(P.instances[i].bound.P, P.instances[i].bound.R) && record_room(P, i))
                    P.rain(i);
            }
        });
    }
    choose_bends();
}

void latch_frame()
{
    Latch& L = g.latch;
    if (L.frame == Device.dwFrame)
        return;
    const bool continuous = L.frame + 1 == Device.dwFrame && !da_history_reset();
    L.frame = Device.dwFrame;
    L.cam = Device.vCameraPosition;
    L.fwd = Device.vCameraDirection;
    // Render pixels per metre at one metre of view depth (the upscaler's input height).
    const float render_h = float(std::max(Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight, 1u));
    L.px_per_m = render_h / (2.f * std::tan(deg2rad(Device.fFOV) * 0.5f));
    if (g_pGamePersistent)
    {
        const env::WeatherFrame& weather = env::frame().weather;
        const env::WindFrame& air = env::frame().wind;
        const env::WindFrame& air_prev = da_environment_prev().wind;
        L.wind_field.set(air.field_ofs.x, air.field_ofs.y, air.norm, air.gust);
        L.wind_field_prev.set(air_prev.field_ofs.x, air_prev.field_ofs.y, air_prev.norm, air_prev.gust);
        L.wind_hx = _sin(air.dir);
        L.wind_hz = _cos(air.dir);
        L.sun = env::frame().weather.sun_dir;
        L.sun.invert();
        if (L.sun.square_magnitude() < 1e-6f)
            L.sun.set(0.f, 1.f, 0.f);
        L.sun.normalize();
        L.far_plane = weather.far_plane;
        FTreeVisual::FrameWind(L.tree_wave, L.tree_wind, L.tree_wave_prev, L.tree_wind_prev);
        for (u32 k = 0; k < 2; ++k)
        {
            L.wm_pos[0][k] = air.motor_pos[k];
            L.wm_par[0][k] = air.motor_par[k];
            L.wm_pos[1][k] = air_prev.motor_pos[k];
            L.wm_par[1][k] = air_prev.motor_par[k];
        }
        L.wm_n[0] = air.motors;
        L.wm_n[1] = air_prev.motors;
    }
    // The shaders' clock (r3\da_shrub_common.h shrub_fq): the frame times summed in double and wrapped at 64 s; the
    // float seconds since the start keep whole milliseconds only after a couple of hours.
    g.clock = std::fmod(g.clock + double(Device.fTimeDelta), 64.0);
    const float now = float(g.clock);
    L.time_prev = continuous ? L.time : now;
    L.time = now;
    L.motion = da_motion_vectors_active() || ps_r__motion_vectors;
    // The shaders' flag: 0 no vectors, 1 vectors, 2 vectors a temporal filter sums with the frames.
    L.motion_k = L.motion ? (da_temporal_active() ? 2.f : 1.f) : 0.f;
    const SSnowFrame& snow = da_snow_frame();
    // Snow holds on the branches while it is fresh, less as it settles and ages - a thin line on their tops stays
    // all winter (old snow at a fifth of it left the crowns bare through most of January).
    L.snow = snow.active ? std::clamp(snow.cover.x * (snow.state.x + g_plant_snow->settled * snow.state.y + g_plant_snow->old * snow.state.z), 0.f, 1.f) : 0.f;
    const float day = da_season_day();
    if (day != g.tab_day)
    {
        if (plants().loaded)
            plants().fill_tables(day, g.tables);
        g.tab_day = day;
        g.tab_upload = true;
    }
}

// The bushes' bends for a shader that reads them (r3\da_tree_mesh_bend.h da_plant_bend).
void set_bend(CBackend& cmd)
{
    cmd.set_c("da_plant_bend", float(g.bend_cap), float(std::min(g.bend_prev_n, g.bend_prev_cap)), 0.f, 0.f);
}

// A frame pass's light side and texel (metres): the view's none, a cascade's, the rain map's from above.
void pass_light(u32 pass, Fvector& sun, float& texel)
{
    texel = 0.f;
    sun = g.latch.sun;
    if (pass == kRainPass)
    {
        texel = 2.f * RImplementation.r_rain.square.half / float(std::max(u32(RImplementation.o.rain_smapsize), 64u));
        sun.set(0.f, 1.f, 0.f);
    }
    else if (pass)
        texel = cascade_texel(pass - 1);
}

// ======================================================================================================
// Setup
// ======================================================================================================
// Every shader and texture array ships with the content: an install with older shaders has none of them, compiling
// a missing file is fatal, and a missing array would bind the engine's 2D stand-in (every leaf cut away).
constexpr pcstr kShaderFiles[] = {"da_shrub_wood.ps", "da_shrub_wood_solid.ps", "da_shrub_wood_far.ps", "da_shrub_leaf.ps",
    "da_shrub_leaf_shadow.ps", "da_shrub_bloom.ps", "da_tree_mesh_wood.vs", "da_tree_mesh_wood_far.vs", "da_tree_mesh_wood_shadow.vs",
    "da_tree_mesh_leaf.vs", "da_tree_mesh_leaf_shadow.vs", "da_tree_mesh_leaf_far.vs", "da_tree_mesh_leaf_far_shadow.vs",
    "da_tree_mesh_leaf_depth.vs", "da_tree_mesh_leaf_far_depth.vs",
    "da_tree_mesh_bloom.vs", "da_tree_mesh_cut.cs", "da_tree_mesh_pick.cs", "da_tree_mesh_bend.cs", "da_tree_lod.vs", "da_tree_lod.ps",
    "da_tree_stamp.h", "da_tree_stamp.vs", "da_tree_stamp.ps"};

bool shaders_present()
{
    for (pcstr file : kShaderFiles)
        if (!shader_file_exists(file))
            return false;
    const PlantTextures& textures = *g_plant_textures;
    for (const shared_str& file : {textures.leaf, textures.leaf_relief, textures.bark, textures.bark_relief})
    {
        string_path fn;
        if (!texture_file(fn, "$game_textures$", file.c_str()))
            return false;
    }
    return true;
}

bool ready(const ref_shader& s)
{
    return s && s->E[0] && !s->E[0]->passes.empty() && s->E[0]->passes[0]->program->sh;
}
bool ready_cs(const ref_shader& s) { return s && s->E[0] && !s->E[0]->passes.empty() && s->E[0]->passes[0]->compute(); }

void release_gpu()
{
    g.s_bend.destroy();
    for (GpuBuffer* b : {&g.inst_b, &g.tables_b, &g.bend_b, &g.bend_jobs_b})
        b->release();
    g.bend_jobs.clear();
    g.bend_n = g.bend_prev_n = g.bend_cap = g.bend_prev_cap = 0;
    g.bend_failed = g.bend_ready = false;
    g.gpu = false;
}

void release_all()
{
    // The stock models come back into their hierarchies before anything of the level goes.
    plants().release();
    release_gpu();
    // Every file-scope value belongs to one level (second-load bugs): the next one starts from scratch.
    const u32 preset = g.preset;
    g.~State();
    new (&g) State();
    g.preset = preset;
}

// The bend buffer holds this frame's records (and a quarter more for the bushes a local light adds later) and the
// nearest bushes' a frame back: grown here only, in Calculate, before the cascades' tasks bind it.
void bend_reserve()
{
    if (g.bend_failed || (g.bend_n <= g.bend_cap && g.bend_prev_n <= g.bend_prev_cap))
        return;
    const u32 cap = std::max(g.bend_cap, std::min(g.bend_n + g.bend_n / 4, kBendMax) + 16384u);
    const u32 prev_cap = std::max(g.bend_prev_cap, std::min(g.bend_prev_n + g.bend_prev_n / 4 + 8192u, kBendPrevMax));
    if (!make_buffer(g.bend_b, (cap + prev_cap) * kBendRec, nullptr, true, true, 0, "veg bends"))
    {
        Msg("! [veg] the bend buffer (%u + %u axes) could not be created: the bushes stand at rest", cap, prev_cap);
        g.bend_b.release();
        g.bend_cap = g.bend_prev_cap = 0;
        g.bend_failed = true;
        return;
    }
    g.bend_cap = cap;
    g.bend_prev_cap = prev_cap;
}

// The bends of jobs [first, first + count) (r3\da_tree_mesh_bend.cs).
void bend_dispatch(CBackend& cmd, u32 first, u32 count)
{
    if (!count || !g.bend_b.uav || !plants().axes_b.srv)
        return;
    const Latch& L = g.latch;
    cmd.set_Shader(g.s_bend);
    const u32 gx = std::min(count, 32768u), gy = (count + gx - 1) / gx;
    cmd.set_c("da_plant_jobs0", float(first), float(count), float(gx), 0.f);
    set_bend(cmd);
    cmd.set_c("da_shrub_time", L.time, L.time_prev, L.motion_k, 0.f);
    cmd.set_Resource(gvk::Stage::CS, 1, plants().axes_b.srv);
    cmd.set_Resource(gvk::Stage::CS, 2, g.inst_b.srv);
    cmd.set_Resource(gvk::Stage::CS, 7, g.bend_jobs_b.srv);
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const u32 initial = ~0u;
    ctx->CSSetUnorderedAccessViews(0, 1, &g.bend_b.uav, &initial);
    cmd.Compute(gx, gy, 1);
    gvk::UnorderedAccessView* none = nullptr;
    ctx->CSSetUnorderedAccessViews(0, 1, &none, &initial);
}

// Words [first, the end) of the frame's jobs to the GPU.
void upload_jobs(gvk::Context* ctx, u32 first)
{
    if (g.bend_jobs.size() <= first)
        return;
    const gvk::Box box{first * 4, 0, 0, u32(g.bend_jobs.size()) * 4, 1, 1};
    ctx->UpdateSubresource(g.bend_jobs_b.buf, 0, &box, g.bend_jobs.data() + first, 0, 0);
}
} // namespace

bool da_veg_active() { return plants_on(); }

void da_veg_apply_preset(u32 preset)
{
    g.preset = std::min(preset, 4u);
    plants().apply_preset(g.preset);
}

void da_veg_level_unload()
{
    release_all();
    g.failed = false;
}

void da_veg_destroy()
{
    release_all();
    plants().drop_data();
    g.failed = false;
}

namespace
{
// The core's part of what the plants need on the GPU, then the plants.
void grow_level()
{
    CGpuTimers::RegisterField("veg_wait", [] {
        const u64 ticks = g_wait_ticks.exchange(0, std::memory_order_relaxed);
        const u32 frames = g_wait_frames.exchange(0, std::memory_order_relaxed);
        return frames ? float(double(ticks) * 1000.0 / double(CPU::qpc_freq) / frames) : 0.f;
    });
    Population& P = plants();
    P.apply_preset(g.preset);
    if (!P.choose())
        return;
    const auto fail = [](pcstr why) {
        Msg("! [veg] the vegetation is off on this level (%s): the stock models stand", why);
        release_all();
        g.failed = true;
    };
    static CBlender_da_shrub_compute b_bend("da_tree_mesh_bend");
    g.s_bend.create(&b_bend, "r2" DELIMITER "da_tree_mesh_bend");
    if (!ready_cs(g.s_bend))
        return fail("the bends' shader failed to compile");
    if (!make_buffer(g.inst_b, kMaxInstances * kInstRec, nullptr, false, true, 0, "veg instances") || !make_buffer(g.tables_b, kTabTotal * 16, nullptr) ||
        !make_buffer(g.bend_jobs_b, kMaxBendJobs * kBendJobRec, nullptr))
        return fail("the frame buffers could not be created");
    g.gpu = true;
    P.grow();
    g.tab_day = -1000.f;
    g.latch.frame = u32(-1);
}
} // namespace

void da_veg_level_load(xray::load::Graph& load)
{
    using xray::load::Lane;
    load.add({.name = "the plants' kinds", .needs = {IGame_Persistent::LEVEL_KNOWN}, .lane = Lane::Beside,
        .work = [] { plants().read_kinds(shaders_present()); }});
    load.add({.name = "the models of the level's own plants", .needs = {"the plants' kinds"}, .lane = Lane::Beside,
        .work = [] { plants().read_own_models(); }});
    load.add({.name = "the plants' places", .needs = {"the plants' kinds"}, .work = [] { plants().find_places(); }});
    load.add({.name = "the models of the other plants", .needs = {"the plants' places", "the models of the level's own plants"},
        .lane = Lane::Beside, .work = [] { plants().read_other_models(); }});
    load.add({.name = "the plants", .needs = {"the models of the other plants"}, .work = &grow_level});
    load.add({.name = "the plants' billboards", .work = [] { plants().take_places(); }});
    load.add({.name = IRender::LEVEL_STANDS, .needs = {"the plants"}, .lane = Lane::Beside, .work = [] { plants().collide(); }});
}

void da_veg_apply_switch()
{
    Population& P = plants();
    const bool outdated = P.loaded && P.outdated();
    if (!P.loaded || (P.detached == P.wanted() && !outdated))
        return;
    // The ray tracing scene holds the hierarchies' trees and the plants' meshes: it lets go of them first and gathers
    // them again after the stock models left (or rejoined) their parents and the meshes are the preset's.
    da_rt_level_unload();
    if (outdated)
        P.refit();
    P.set_detached(P.wanted(), true);
    da_rt_level_load();
    da_history_request_reset(outdated ? "the plants' preset" : "r__trees");
}

namespace
{
// The frame's pick on a worker (da_veg_frame_begin), joined by da_veg_frame_prepare.
TaskHandle g_frame_task;

void frame_pick()
{
    plants().cpu_frames.fetch_add(1, std::memory_order_relaxed);
    {
        CpuSpan span;
        latch_frame();
    }
    build_frame();
}
} // namespace

void da_veg_frame_begin()
{
    if (g_frame_task || !da_veg_active())
        return;
    // It reads the camera, the environment, the occlusion raster and the sun's and rain's decisions, and writes only
    // the vegetation's own frame: the main view's walk beside it touches none of that.
    g_frame_task = TaskScheduler->AddTask("vegetation: choose", [] { frame_pick(); });
}

void da_veg_frame_prepare(CBackend& cmd)
{
    const u64 t0 = CPU::QPC();
    if (const TaskHandle task = std::exchange(g_frame_task, {}))
        TaskScheduler->Wait(task);
    else if (da_veg_active())
        frame_pick();
    g_wait_ticks.fetch_add(CPU::QPC() - t0, std::memory_order_relaxed);
    g_wait_frames.fetch_add(1, std::memory_order_relaxed);
    if (!da_veg_active())
        return;
    CpuSpan span;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    if (g.tab_upload)
    {
        ctx->UpdateSubresource(g.tables_b.buf, 0, nullptr, g.tables, 0, 0);
        g.tab_upload = false;
    }
    if (!g.inst_records.empty())
    {
        const gvk::Box box{0, 0, 0, u32(g.inst_records.size()), 1, 1};
        ctx->UpdateSubresource(g.inst_b.buf, 0, &box, g.inst_records.data(), 0, 0);
    }
    upload_jobs(ctx, 0);
    bend_reserve();
    plants().frame_upload(cmd);
    g.bend_ready = true;
}

void da_veg_bend(CBackend& cmd)
{
    if (!da_veg_active() || g.latch.frame != Device.dwFrame || !std::exchange(g.bend_ready, false))
        return;
    CGpuTimerScope gpu(CGpuTimers::ShrubsBend);
    bend_dispatch(cmd, 0, u32(g.bend_jobs.size() / 4));
}

void da_veg_render_gbuffer(CBackend& cmd)
{
    if (!da_veg_active() || g.latch.frame != Device.dwFrame)
        return;
    Population& P = plants();
    if (P.casts(0))
    {
        CGpuTimerScope gpu(CGpuTimers::Trees);
        cmd.set_xform_world(Fidentity);
        Fvector sun;
        float texel;
        pass_light(0, sun, texel);
        P.render(cmd, 0, sun, texel);
        cmd.set_CullMode(CULL_CCW);
    }
    P.render_billboards(cmd);
}

bool da_veg_casts(u32 cascade)
{
    if (!da_veg_active())
        return false;
    if (g.latch.frame != Device.dwFrame)
    {
        g.stale_passes.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return cascade < plants().cascades && plants().casts(1 + cascade);
}

namespace
{
void render_shadow(CBackend& cmd, u32 pass)
{
    cmd.set_xform_world(Fidentity);
    Fvector sun;
    float texel;
    pass_light(pass, sun, texel);
    plants().render(cmd, pass, sun, texel);
    cmd.set_CullMode(CULL_CCW);
}
} // namespace

void da_veg_cut_cascade(CBackend& cmd, u32 cascade, const Fmatrix& combine)
{
    if (!da_veg_casts(cascade))
        return;
    // A caster between the box and the sun still casts into it: the planes toward the sun and away from it stay out.
    CFrustum box;
    box.CreateFromMatrix(const_cast<Fmatrix&>(combine), FRUSTUM_P_LRTB);
    Fvector4 planes[6];
    for (u32 k = 0; k < 6; ++k)
        planes[k] = k < box.p_count ? Fvector4{box.planes[k].n.x, box.planes[k].n.y, box.planes[k].n.z, box.planes[k].d}
                                    : Fvector4{0.f, 0.f, 0.f, -1e9f};
    plants().cut_cascade(cmd, 1 + cascade, planes);
}

void da_veg_cut_view(CBackend& cmd)
{
    if (da_veg_active() && g.latch.frame == Device.dwFrame && plants().casts(0))
        plants().cut_cascade(cmd, 0, nullptr);
}

void da_veg_render_cascade(CBackend& cmd, u32 cascade)
{
    if (da_veg_casts(cascade))
        render_shadow(cmd, 1 + cascade);
}

bool da_veg_casts_rain() { return da_veg_active() && g.latch.frame == Device.dwFrame && plants().casts(kRainPass); }

void da_veg_render_rain(CBackend& cmd)
{
    if (da_veg_casts_rain())
        render_shadow(cmd, kRainPass);
}

namespace
{
u32 held_size(const void* key, u32 size)
{
    const u32 now = Device.dwFrame;
    const float hold = g_plant_shadows->lamp_size_hold;
    // (Lights not seen for a few seconds are forgotten.)
    std::erase_if(g.light_sizes, [now](const LightSize& h) { return h.frame + g_plant_shadows->lamp_forgotten < now; });
    for (LightSize& h : g.light_sizes)
        if (h.key == key)
        {
            if (float(size) > float(h.size) * hold || float(size) * hold < float(h.size))
                h.size = size;
            h.frame = now;
            return h.size;
        }
    g.light_sizes.push_back({key, size, now});
    return size;
}
} // namespace

void da_veg_lights_prepare(CBackend& cmd, const DaVegLight* lights, u32 count)
{
    if (g.lights_frame != Device.dwFrame)
    {
        g.lights.clear();
        g.lights_frame = Device.dwFrame;
        g.lights_offered = g.lights_near = 0;
    }
    if (!da_veg_active() || g.latch.frame != Device.dwFrame || !count)
        return;
    CpuSpan span;
    const Latch& L = g.latch;
    Population& P = plants();
    const u32 rec_before = g.records, jobs_before = u32(g.bend_jobs.size());
    const bool bushes = ps_r__shrubs != 0;
    g.lights_offered += count;
    for (u32 li = 0; li < count; ++li)
    {
        const DaVegLight& light = lights[li];
        // (The plants' shadows of a lamp fade out before the lamp is too far to have them.)
        const float share = fade_out(g_plant_sight->lamp_reach, light.position.distance_to(L.cam));
        if (share <= 0.f || light.range <= 0.f)
            continue;
        ++g.lights_near;
        CFrustum frustum;
        frustum.CreateFromMatrix(const_cast<Fmatrix&>(light.combine), FRUSTUM_P_ALL & ~FRUSTUM_P_NEAR);
        Fbox reach;
        reach.set(light.position, light.position);
        reach.grow(light.range);
        LightDraw draw_l;
        draw_l.key = light.key;
        draw_l.to_light.invert(light.direction);
        if (draw_l.to_light.square_magnitude() < 1e-6f)
            draw_l.to_light.set(0.f, 1.f, 0.f);
        draw_l.to_light.normalize();
        // The light's texel at half its reach: its cone over its map.
        draw_l.texel = light.range * std::tan(std::clamp(light.cone, 0.1f, 3.0f) * 0.5f) / float(std::max(light.smap_size, 32u));
        const float px_m = float(held_size(light.key, std::max(light.smap_size, 32u))) / (2.f * std::tan(std::clamp(light.cone, 0.1f, 3.0f) * 0.5f));
        P.light_begin(light.key);
        for_cells(P, reach, [&](const Cell& cell) {
            for (u32 k = cell.first; k < cell.first + cell.count; ++k)
            {
                const u32 i = P.cell_items[k];
                const Instance& I = P.instances[i];
                // (By the sphere the crown sways in, against the light's range and its cone.)
                const float r = I.bound.R * kSwayMargin;
                if ((I.bush && !bushes) || I.bound.P.distance_to(light.position) > light.range + r ||
                    !frustum.testSphere_dirty(I.bound.P, r) || !record_room(P, i))
                    continue;
                P.light(i, px_m, light.position, share);
            }
        });
        if (P.light_end())
            g.lights.push_back(draw_l);
    }
    // The bushes only a light reaches bend too, in the room the frame's left.
    for (u32 r = rec_before; r < g.records; ++r)
        if (const Instance& I = P.instances[g.rec_inst[r]]; I.bush)
            bend_record(P, r, std::max(I.bound.P.distance_to(L.cam) - 0.5f * I.bound.R, 0.f), g.bend_cap);
    P.lights_upload(cmd);
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    if (g.records > rec_before)
    {
        const gvk::Box box{rec_before * kInstRec, 0, 0, u32(g.inst_records.size()), 1, 1};
        ctx->UpdateSubresource(g.inst_b.buf, 0, &box, g.inst_records.data() + size_t(rec_before) * kInstRec, 0, 0);
    }
    if (const u32 jobs = u32(g.bend_jobs.size() - jobs_before) / 4)
    {
        upload_jobs(ctx, jobs_before);
        // (They add to the frame's: the timers sum a slot's brackets, the immediate context's alone.)
        if (cmd.context_id == HW.IMM_CTX_ID)
        {
            CGpuTimerScope gpu(CGpuTimers::ShrubsBend);
            bend_dispatch(cmd, jobs_before / 4, jobs);
        }
        else
            bend_dispatch(cmd, jobs_before / 4, jobs);
    }
}

bool da_veg_light_casts(const void* light)
{
    for (const LightDraw& l : g.lights)
        if (l.key == light)
            return true;
    return false;
}

void da_veg_render_light(CBackend& cmd, const void* light)
{
    for (const LightDraw& l : g.lights)
    {
        if (l.key != light)
            continue;
        cmd.set_xform_world(Fidentity);
        plants().render_light(cmd, light, l.to_light, l.texel);
        cmd.set_CullMode(CULL_CCW);
        return;
    }
}

bool da_veg_rays(DaVegRays& out)
{
    out = {};
    if (plants().detached)
        plants().rays(out);
    return !out.plants.empty();
}

bool da_veg_rt_tables(gvk::Buffer*& buffer, u32& prof_f4, u32& seas_first, u32& seas_f4, float& snow)
{
    if (!da_veg_active() || !g.tables_b.buf)
        return false;
    buffer = g.tables_b.buf;
    prof_f4 = kProfF4;
    seas_first = kTabSeas;
    seas_f4 = kSeasF4;
    snow = g.latch.snow;
    return true;
}

// (rt_canopy of rt\rt_geometry.hlsli does the same.)
float da_veg_leaves(u32 species, float lead, float youth)
{
    const Fvector4* seas = &g.tables[kTabSeas + species * kSeasF4];
    const float out = std::lerp(seas[0].x, seas[3].w, lead), fallen = std::lerp(seas[0].w, seas[5].w, lead);
    const float marcescent = g.tables[species * kProfF4 + 6].x * std::lerp(0.08f, 1.f, youth);
    return std::max(out * (1.f - fallen), marcescent);
}

namespace da_veg
{
// The frame's figures for the stats.
u32 frame_records() { return g.records; }
u32 frame_bends() { return g.bend_n; }
u32 lights_cast() { return u32(g.lights.size()); }
u32 lights_offered() { return g.lights_offered; }
u32 lights_near() { return g.lights_near; }
u32 stale_passes() { return g.stale_passes.load(std::memory_order_relaxed); }
Fvector4* tables() { return g.tables; }

// What the plants' motion takes of a pass.
void set_pass(CBackend& cmd, u32 pass, float texel)
{
    const Latch& L = g.latch;
    cmd.set_c("da_shrub_draw", 0.f, 0.f, 0.f, float(pass));
    cmd.set_c("da_shrub_cam", L.cam.x, L.cam.y, L.cam.z, 1.f / std::max(L.px_per_m, 1.f));
    cmd.set_c("da_shrub_time", L.time, L.time_prev, L.motion_k, texel);
    set_bend(cmd);
}

// A SpeedTree model's draws (da_trees.cpp draw_lists): the vegetation's constants, instances, bends and tables bound for
// its shader, the mesh's own buffers the caller's.
void mesh_begin(CBackend& cmd, const ref_shader& shader, u32 pass, const Fvector& sun, float texel)
{
    const Latch& L = g.latch;
    cmd.set_Element(shader->E[0]);
    set_pass(cmd, pass, texel);
    cmd.set_c("da_shrub_chunk0", 0.f, float(ps_r__dbg_wood), 0.f, (ps_r__dbg_trees & 65536) ? 2.f : 0.f);
    cmd.set_c("da_shrub_fwd", L.fwd.x, L.fwd.y, L.fwd.z, float(da_dither_frame()));
    cmd.set_c("da_shrub_sun", sun.x, sun.y, sun.z, L.snow);
    Fvector up;
    cmd.xforms.m_v.transform_dir(up, Fvector{0.f, 1.f, 0.f});
    cmd.set_c("da_shrub_up", up.x, up.y, up.z, 0.f);
    cmd.set_Resource(gvk::Stage::VS, 1, plants().axes_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 2, g.inst_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 4, g.tables_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 5, g.bend_b.srv);
    cmd.set_Resource(gvk::Stage::PS, 4, g.tables_b.srv);
}

bool create_mesh_shaders(MeshShaders& s)
{
    // (The near wood without the widened twig's cut: a mesh's wood is never widened.)
    static CBlender_da_shrub b_wood("da_tree_mesh_wood", "da_shrub_wood_solid", false),
        b_far("da_tree_mesh_wood_far", "da_shrub_wood_far", false), b_shadow("da_tree_mesh_wood_shadow", "null", true),
        b_leaf("da_tree_mesh_leaf", "da_shrub_leaf", false), b_leaf_shadow("da_tree_mesh_leaf_shadow", "da_shrub_leaf_shadow", true),
        b_leaf_far("da_tree_mesh_leaf_far", "da_shrub_leaf", false), b_leaf_far_shadow("da_tree_mesh_leaf_far_shadow", "da_shrub_leaf_shadow", true),
        b_leaf_depth("da_tree_mesh_leaf_depth", "null", true), b_leaf_far_depth("da_tree_mesh_leaf_far_depth", "null", true),
        b_bloom("da_tree_mesh_bloom", "da_shrub_bloom", false), b_stamp("da_tree_stamp", "da_tree_stamp", true);
    s.wood.create(&b_wood, "r2" DELIMITER "da_tree_mesh_wood");
    s.wood_far.create(&b_far, "r2" DELIMITER "da_tree_mesh_wood_far");
    s.wood_shadow.create(&b_shadow, "r2" DELIMITER "da_tree_mesh_wood_shadow");
    s.leaf.create(&b_leaf, "r2" DELIMITER "da_tree_mesh_leaf");
    s.leaf_shadow.create(&b_leaf_shadow, "r2" DELIMITER "da_tree_mesh_leaf_shadow");
    s.leaf_far.create(&b_leaf_far, "r2" DELIMITER "da_tree_mesh_leaf_far");
    s.leaf_far_shadow.create(&b_leaf_far_shadow, "r2" DELIMITER "da_tree_mesh_leaf_far_shadow");
    s.leaf_depth.create(&b_leaf_depth, "r2" DELIMITER "da_tree_mesh_leaf_depth");
    s.leaf_far_depth.create(&b_leaf_far_depth, "r2" DELIMITER "da_tree_mesh_leaf_far_depth");
    s.bloom.create(&b_bloom, "r2" DELIMITER "da_tree_mesh_bloom");
    s.stamp.create(&b_stamp, "r2" DELIMITER "da_tree_stamp");
    static CBlender_da_shrub_compute b_cut("da_tree_mesh_cut");
    s.cut.create(&b_cut, "r2" DELIMITER "da_tree_mesh_cut");
    static CBlender_da_shrub_compute b_pick("da_tree_mesh_pick");
    s.pick.create(&b_pick, "r2" DELIMITER "da_tree_mesh_pick");
    return ready(s.wood) && ready(s.wood_far) && ready(s.wood_shadow) && ready(s.leaf) && ready(s.leaf_shadow) && ready(s.leaf_far) &&
           ready(s.leaf_far_shadow) && ready(s.leaf_depth) && ready(s.leaf_far_depth) && ready(s.bloom) && ready(s.stamp) && ready_cs(s.cut) && ready_cs(s.pick);
}

bool mesh_cut_ready(const MeshShaders& s) { return ps_r__trees_cut && ready_cs(s.cut) && g.inst_b.srv; }

bool mesh_cut(CBackend& cmd, const MeshShaders& s, const GpuBuffer& items, const GpuBuffer& table, const GpuBuffer& out, const GpuBuffer& args,
    u32 row0, u32 rows, const Fvector4* planes, bool restore)
{
    if (!rows || !mesh_cut_ready(s) || !items.srv || !table.srv || !out.uav || !args.uav)
        return false;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const bool view = !planes;
    const bool hzb = view && ps_r__trees_occlusion && da_hzb_build_stage(cmd);
    if (view)
        planes = g.cut_planes;
    cmd.set_Shader(&*s.cut);
    cmd.set_c("da_tree_mesh_cut", float(row0), float(rows), 0.f, 0.f);
    for (u32 k = 0; k < 6; ++k)
        cmd.set_ca("da_tree_cut_planes", k, planes[k].x, planes[k].y, planes[k].z, planes[k].w);
    da_hzb_bind(cmd, 8, hzb);
    cmd.set_Resource(gvk::Stage::CS, 2, g.inst_b.srv);
    cmd.set_Resource(gvk::Stage::CS, 9, items.srv);
    cmd.set_Resource(gvk::Stage::CS, 10, table.srv);
    const u32 initial[2] = {~0u, ~0u};
    gvk::UnorderedAccessView* uavs[2] = {out.uav, args.uav};
    gvk::UnorderedAccessView* none[2]{};
    ctx->CSSetUnorderedAccessViews(0, 2, uavs, initial);
    cmd.Compute(rows, 1, 1);
    ctx->CSSetUnorderedAccessViews(0, 2, none, initial);
    // The compute pass leaves the G-buffer's targets, viewport and stencil to the draws after it (a caller inside another
    // break restores them itself).
    if (view && restore)
        RImplementation.Target->phase_scene_begin_parallel(cmd, cmd.xforms.m_motion_pass);
    return true;
}

void mesh_pick(CBackend& cmd, const MeshShaders& s, const PickBuffers& b, u32 jobs)
{
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const u32 zero[4]{};
    ctx->ClearUnorderedAccessViewUint(b.tally.uav, zero);
    const bool hzb = ps_r__trees_occlusion && da_hzb_build_stage(cmd);
    cmd.set_Shader(&*s.pick);
    set_pass(cmd, 0, 0.f);
    // (The jobs name their draws' records themselves: r3\da_tree_mesh_vs.h tree_mesh_setup.)
    cmd.set_c("da_tree_mesh", 0.f, 0.f, 0.f, std::bit_cast<float>(1u));
    for (u32 k = 0; k < 6; ++k)
        cmd.set_ca("da_tree_cut_planes", k, g.cut_planes[k].x, g.cut_planes[k].y, g.cut_planes[k].z, g.cut_planes[k].w);
    da_hzb_bind(cmd, 6, hzb);
    const std::pair<u32, gvk::ShaderResourceView*> reads[] = {{1, plants().axes_b.srv}, {2, g.inst_b.srv}, {3, b.jobs.srv}, {4, g.tables_b.srv},
        {5, g.bend_b.srv}, {8, b.leaves.srv}, {9, b.items.srv}, {10, b.records.srv}, {16, b.sites.srv}};
    for (const auto& [slot, srv] : reads)
        cmd.set_Resource(gvk::Stage::CS, slot, srv);
    const u32 initial[3] = {~0u, ~0u, ~0u};
    gvk::UnorderedAccessView* uavs[3] = {b.out.uav, b.args.uav, b.tally.uav};
    gvk::UnorderedAccessView* none[3]{};
    ctx->CSSetUnorderedAccessViews(0, 3, uavs, initial);
    cmd.Compute(jobs, 1, 1);
    ctx->CSSetUnorderedAccessViews(0, 3, none, initial);
}

} // namespace da_veg
} // namespace xray::render
