// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ray tracing passes (docs/dead-air/render-features/raytracing.md 3.5-3.7): sun shadows (trace, temporal,
// two a-trous passes), ambient occlusion (trace, temporal, depth-aware upsample into the GTAO target,
// the GTAO guided filter), reflections (requests, trace with on-screen reuse), the reflections of glossy surfaces
// (half-resolution trace, temporal upscale; before combine_1, which reads them) and the r__rt_debug views. Every pass is a
// compute dispatch in a section on the immediate context (da_rt_device.h); the per-frame latch (da_rt.cpp) decides which
// run.

#include "stdafx.h"
#include "xrEngine/env/EnvironmentFrame.h"

#include "da_rt.h"
#include "da_air_lamps.h"
#include "da_rt_device.h"
#include "Layers/Vulkan/Backend/da_dxc.h"
#include "da_light_grid.h"

#include "Layers/Vulkan/Render/light.h"
#include "Layers/Vulkan/Render/da_hzb.h"
#include "Layers/Vulkan/Render/da_scene_light.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "da_lamp_light.h"
#include "da_reflection_look.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
void da_rt_cloud_constants(Fvector4& params, Fvector4& params2, Fvector4& map);

namespace
{
// Pipelines of each effect's passes; an effect missing one never goes live.
struct DaRtPasses
{
    bool ready[u32(RtEffect::Count)]{};
    bool made{};
    DaRtPipeline sun{};
    DaRtPipeline sun_direct{};
    DaRtPipeline temporal{};
    DaRtPipeline atrous_first{};
    DaRtPipeline atrous_last{};
    DaRtPipeline ao_half{};
    DaRtPipeline ao_interleaved{};
    DaRtPipeline ao_temporal{};
    DaRtPipeline guide{};
    DaRtPipeline ao_filter{};
    DaRtPipeline ao_upsample{};
    DaRtPipeline reflections{};
    DaRtPipeline gloss{};
    DaRtPipeline gloss_temporal{};
    DaRtPipeline gi{};
    DaRtPipeline gi_temporal{};
    DaRtPipeline gi_filter{};
    DaRtPipeline lamps{};
    DaRtPipeline air_lamps{};
    DaRtPipeline gi_cache{};
    DaRtPipeline debug{};
};
DaRtPasses g_rt_passes;

// ---- constants shared with rt/rt_common.hlsli and rt/rt_material.hlsli ---------------------------

constexpr u32 kViewHistoryValid = 0x1, kViewVelocity = 0x2;

struct DaRtView
{
    Fmatrix view, inv_view, vp, vp_prev;
    Fvector4 pos_decompress, proj, size, camera, sun;
    u32 scene[4];
    Fvector4 frame;
    u32 veg[4]; // the vegetation tables: slot, season block, rows | profile rows << 16, snow (float bits)
    Fvector4 hud; // the first-person projection's pos_decompress (its own field of view)
};
static_assert(sizeof(DaRtView) == 400);

struct DaRtShade
{
    Fvector4 sun_color, env_color, ambient, fog_params, fog_color, fog, fog2, sky_tint, rain2;
};
static_assert(sizeof(DaRtShade) == 144);

// What the rays' hits take of the frame's lamps (rt/rt_material.hlsli RtLights) beside the world light grid's buffers.
struct DaRtLightBlock
{
    Fvector4 falloff; // da_light_falloff: the inverse-square shape's share, core, gain
    Fvector4 inner, outer; // the grid's levels (da_light_grid.h)
    u32 cache[4]; // x the world cache of the traced light is live (0/1)
};
// The inputs of a pass whose hits take the lamps: its own from t0, the grid's buffers last (da_rt_bind_lights).
using DaRtLitInputs = std::array<gvk::ShaderResourceView*, da_rt_max_inputs>;

struct DaRtSunConstants
{
    DaRtView view;
    Fvector4 params;
};
struct DaRtAoConstants
{
    DaRtView view;
    Fvector4 params;
};
struct DaRtTemporalConstants
{
    DaRtView view;
    Fvector4 temporal, temporal2;
};
struct DaRtAtrousConstants
{
    DaRtView view;
    Fvector4 atrous;
};
struct DaRtAoFilterConstants
{
    DaRtView view;
};
struct DaRtUpsampleConstants
{
    DaRtView view;
    Fvector4 upsample;
};
struct DaRtReflectionConstants
{
    DaRtView view;
    DaRtShade shade;
    Fvector4 refl;
    u32 mask[4];
    Fvector4 clouds, clouds2, cloud_map;
    DaRtLightBlock lights;
};
struct DaRtDebugConstants
{
    DaRtView view;
    u32 debug[4];
};
struct DaRtGlossConstants
{
    DaRtView view;
    DaRtShade shade;
    Fvector4 refl;
    u32 mask[4];
    Fvector4 gloss;
    Fvector4 clouds, clouds2, cloud_map;
    DaRtLightBlock lights;
};
struct DaRtGlossTemporalConstants
{
    DaRtView view;
    Fvector4 temporal, temporal2;
};
struct DaRtGiConstants
{
    DaRtView view;
    DaRtShade shade;
    Fvector4 refl;
    u32 mask[4];
    Fvector4 gi, gi2;
    Fvector4 clouds, clouds2, cloud_map;
    DaRtLightBlock lights;
};
struct DaRtCacheConstants
{
    u32 cache[4]; // x cells, y clear them all (0/1)
    Fvector4 blend; // x the new frame's share of a written cell, y frames an unwritten cell lives
};
struct DaRtGiTemporalConstants
{
    DaRtView view;
    Fvector4 temporal, temporal2;
};
struct DaRtGiFilterConstants
{
    DaRtView view;
    Fvector4 filter;
};
struct DaRtLampConstants
{
    DaRtView view;
    Fvector4 lamps[kRtLampSlots], info[kRtLampSlots];
    u32 count[4];
};
struct DaRtAirLampConstants
{
    DaRtView view;
    Fvector4 grid, range, ray; // r3\da_froxel.h
    Fvector4 falloff, inner, outer; // DaRtLightBlock
};
static_assert(sizeof(DaRtLampConstants) <= da_rt_max_constants && sizeof(DaRtGiConstants) <= da_rt_max_constants &&
    sizeof(DaRtGlossConstants) <= da_rt_max_constants && sizeof(DaRtReflectionConstants) <= da_rt_max_constants);

// The lamps the rays shade this frame (da_rt_lamps_select): the owners (a point lamp's, for its faces) by mask slot.
struct DaRtLampFrame
{
    u32 frame{u32(-1)};
    u32 count{};
    light* owners[kRtLampSlots]{};
    // The stock lit it without a shadow: its fixture may sink into the ceiling it hangs from.
    bool unshadowed[kRtLampSlots]{};
    bool traced{};
} g_rt_lamps;

// The sun's shadow (raytracing.md 3.5).
struct RtSunLook
{
    float disc{}; // the tangent of the disc's radius: the penumbra per metre of occluder distance
    float reach{};
    float offset{}, offset_per_metre{}; // along the normal, by the view depth
    float history_frames{}, least_fresh{}, clip_widening{};
    float moving_fresh{}; // where a moving object casts: its shadow follows it
    float filter_plane{}, filter_normal{};

    void Read(const Tuning::Section& in)
    {
        in(disc, "disc");
        in(reach, "reach");
        in(offset, "offset");
        in(offset_per_metre, "offset_per_metre");
        in(history_frames, "history_frames", 1.f);
        in(least_fresh, "least_fresh");
        in(clip_widening, "clip_widening");
        in(moving_fresh, "moving_fresh");
        in(filter_plane, "filter_plane");
        in(filter_normal, "filter_normal");
    }
};
const Tuning::Table<RtSunLook> g_rt_sun_look{"engine_ray_tracing_sun"};

struct RtOcclusionLook
{
    float trunk_height{}; // above its root: what of a trunk the rays see
    float clip_widening{};

    void Read(const Tuning::Section& in)
    {
        in(trunk_height, "trunk_height");
        in(clip_widening, "clip_widening");
    }
};
const Tuning::Table<RtOcclusionLook> g_rt_occlusion_look{"engine_ray_tracing_occlusion"};

// The global illumination (raytracing.md 3.11) and the world cache of the traced light (3.15).
struct RtIndirectLook
{
    float glow{}, clip{}, least_fresh{}, own_sample{};
    float canopy{}, canopy_reach{};
    float filter_plane{}, filter_normal{}, filter_light{};
    float cache_fresh{}, cache_life{};

    void Read(const Tuning::Section& in)
    {
        in(glow, "glow");
        in(clip, "clip");
        in(least_fresh, "least_fresh");
        in(own_sample, "own_sample");
        in(canopy, "canopy");
        in(canopy_reach, "canopy_reach");
        in(filter_plane, "filter_plane");
        in(filter_normal, "filter_normal");
        in(filter_light, "filter_light");
        in(cache_fresh, "cache_fresh");
        in(cache_life, "cache_life");
    }
};
const Tuning::Table<RtIndirectLook> g_rt_indirect_look{"engine_ray_tracing_indirect"};

// The reach of a lamp's own fixture its shadow rays stop short of; for a lamp the stock lit unshadowed (placed knowing
// nothing would shadow it, often sunk into its ceiling or wall) a share of its range, to a ceiling.
struct RtLampLook
{
    float fixture{}, fixture_unshadowed{}, fixture_most{};

    void Read(const Tuning::Section& in)
    {
        in(fixture, "fixture", 0.f);
        in(fixture_unshadowed, "fixture_unshadowed");
        in(fixture_most, "fixture_most", fixture);
    }
};
const Tuning::Table<RtLampLook> g_rt_lamp_look{"engine_ray_tracing_lamps"};

struct RtReflectionLook
{
    float least_reach{};
    float screen_edge{}; // where a march over the screen gives way to the traced hit

    void Read(const Tuning::Section& in)
    {
        in(least_reach, "least_reach");
        in(screen_edge, "screen_edge");
    }
};
const Tuning::Table<RtReflectionLook> g_rt_reflection_look{"engine_ray_tracing_reflections"};

// The glossy reflections (raytracing.md 3.9), beside what they share with the screen's own (da_reflection_look.h).
struct RtGlossLook
{
    float clip{}, least_fresh{}, reach{};
    u32 steps{};

    void Read(const Tuning::Section& in)
    {
        in(clip, "clip");
        in(least_fresh, "least_fresh");
        in(reach, "reach");
        in(steps, "steps", 1u);
    }
};
const Tuning::Table<RtGlossLook> g_rt_gloss_look{"engine_ray_tracing_gloss"};

// The input the marching passes read the depth's pyramid from (r3\rt\rt_reflect.hlsli rf_range).
constexpr u32 kMarchRange = 9u;

// The tiers of r__rt_quality (raytracing.md 3.14): Low, Medium, High, Ultra, in this order in every key.
struct RtTiers
{
    std::array<DaRtTier, 4> tiers{};

    void Each(const Tuning::Section& in, bool DaRtTier::*member, pcstr key)
    {
        std::array<u32, 4> values{};
        in(values, key, 0u, 1u);
        for (size_t i = 0; i < tiers.size(); ++i)
            tiers[i].*member = values[i] != 0u;
    }
    template <typename T>
    void Each(const Tuning::Section& in, T DaRtTier::*member, pcstr key, std::type_identity_t<T> least,
        std::type_identity_t<T> most = std::numeric_limits<T>::max())
    {
        std::array<T, 4> values{};
        in(values, key, least, most);
        for (size_t i = 0; i < tiers.size(); ++i)
            tiers[i].*member = values[i];
    }
    void Read(const Tuning::Section& in)
    {
        Each(in, &DaRtTier::sun_jitter, "sun_jitter");
        Each(in, &DaRtTier::sun_filter, "sun_filter");
        Each(in, &DaRtTier::ao_half, "ao_half");
        Each(in, &DaRtTier::ao_reach, "ao_reach", 0.f);
        Each(in, &DaRtTier::ao_frames, "ao_frames", 1.f);
        Each(in, &DaRtTier::refl_reach, "refl_reach", 0.f);
        Each(in, &DaRtTier::refl_foliage, "refl_foliage");
        Each(in, &DaRtTier::refl_sun_rays, "refl_sun_rays");
        Each(in, &DaRtTier::objects_radius, "objects_radius", 0.f);
        Each(in, &DaRtTier::characters_radius, "characters_radius", 0.f);
        Each(in, &DaRtTier::characters_most, "characters_most", 0u);
        Each(in, &DaRtTier::new_objects, "new_objects", 1u);
        Each(in, &DaRtTier::refl_steps, "refl_steps", 1u);
        Each(in, &DaRtTier::gloss, "gloss");
        Each(in, &DaRtTier::sun_rays, "sun_rays", 1u);
        Each(in, &DaRtTier::gloss_foliage, "gloss_foliage");
        Each(in, &DaRtTier::gi_rays, "gi_rays", 1u);
        Each(in, &DaRtTier::gi_reach, "gi_reach", 0.f);
        Each(in, &DaRtTier::gi_frames, "gi_frames", 1.f);
        Each(in, &DaRtTier::gi_filter, "gi_filter", 1u, 8u);
        Each(in, &DaRtTier::gi_foliage, "gi_foliage");
        Each(in, &DaRtTier::lamps_max, "lamps_max", 0u, kRtLampSlots);
        Each(in, &DaRtTier::lamp_rays, "lamp_rays", 1u);
        Each(in, &DaRtTier::lamp_bulb, "lamp_bulb", 0.f);
        Each(in, &DaRtTier::gi_cache, "gi_cache");
    }
};
const Tuning::Table<RtTiers> g_rt_tiers{"engine_ray_tracing"};

gvk::ShaderResourceView* da_rt_srv(const ref_rt& rt) { return rt && rt->pTexture ? rt->pTexture->get_SRView() : nullptr; }

gvk::ShaderResourceView* da_rt_srv(const ref_texture& t)
{
    if (!t)
        return nullptr;
    t->Pin();
    return t->get_SRView();
}

u32 da_rt_groups(u32 size) { return (size + 7) / 8; }

const ref_rt& da_rt_depth(const CRenderTarget& t) { return t.rt_Render_Depth; }

DaRtView da_rt_view(u32 flags)
{
    DaRtView v{};
    v.view = Device.mView;
    v.inv_view = Device.mInvView;
    v.vp = da_vp_nojit();
    v.vp_prev = da_vp_prev();
    v.pos_decompress = da_pos_decompress(Device.fFOV);
    const Fmatrix& P = Device.mProject;
    const float far_z = _abs(1.f - P.k.z) > 1e-6f ? P.c.z / (1.f - P.k.z) : 10000.f;
    v.proj.set(P.k.z, P.c.z, tanf(deg2rad(Device.fFOV) * 0.5f), far_z);
    const float w = float(Device.dwRenderWidth), h = float(Device.dwRenderHeight);
    v.size.set(w, h, 1.f / w, 1.f / h);
    v.camera.set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, Device.fTimeGlobal);
    Fvector to_sun{0.f, 1.f, 0.f};
    if (const light* sun = static_cast<light*>(RImplementation.Lights.sun._get()))
        to_sun.invert(sun->direction).normalize_safe();
    v.sun.set(to_sun.x, to_sun.y, to_sun.z, g_rt_sun_look->disc);
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    const CRenderTarget& t = *frame_target();
    v.scene[0] = scene.static_instances;
    v.scene[1] = scene.static_texture_base;
    v.scene[2] = flags | (t.velocity_ready() ? kViewVelocity : 0u);
    v.scene[3] = Device.dwFrame;
    // The frame's textures are jittered; the alpha test clips where the G-buffer does (da_aref_u); the first-person HUD
    // is drawn into the depth range's top slice (rt_is_hud).
    const Fvector2 jitter = da_jitter_px();
    v.frame.set(jitter.x, jitter.y, float(ps_r__aref_quality) / 255.f, r2_hud_depth_limit);
    // The plants by their species' day (rt_geometry.hlsli rt_veg_*), the snow on the branches.
    gvk::Buffer* veg = nullptr;
    u32 prof = 0, seas_first = 0, seas = 0;
    float snow = 0.f;
    if (!da_veg_rt_tables(veg, prof, seas_first, seas, snow))
        snow = 0.f;
    v.veg[0] = scene.veg_tables;
    v.veg[1] = scene.veg_seas;
    v.veg[2] = scene.veg_rows | (scene.veg_prof << 16);
    v.veg[3] = std::bit_cast<u32>(snow);
    v.hud = da_pos_decompress(psHUD_FOV * Device.fFOV);
    return v;
}

// combine_1's lighting and haze constants (da_scene_light.h), for the reflections' off-screen hits. The fog's colour is the
// weather's own, without the flash of a discharge.
DaRtShade da_rt_shade()
{
    DaRtShade s{};
    if (const light* sun = static_cast<light*>(RImplementation.Lights.sun._get()))
        s.sun_color.set(sun->color.r, sun->color.g, sun->color.b, 0.f);
    s.env_color = da_scene_env();
    s.ambient = da_scene_ambient();
    s.fog_params = da_scene_fog_params();
    const Fvector& fog_color = env::frame().weather.fog_color;
    s.fog_color.set(fog_color.x, fog_color.y, fog_color.z, 0.f);
    s.fog = da_scene_fog();
    s.fog2 = da_scene_fog2();
    s.sky_tint = da_scene_sky_tint();
    const SPrecipState& precipitation = env::frame().precipitation;
    s.rain2.set(precipitation.rain_mmh, precipitation.extinction, 0.f, 0.f);
    return s;
}

// The lamps round the rays' hits and whether the world cache of the traced light holds anything: a pass's constants and
// the grid's buffers among its inputs; the pass binds the cache (da_rt_cache_address).
void da_rt_bind_lights(DaRtLightBlock& b, DaRtLitInputs& inputs, const DaRtTargets* rt)
{
    const DaLightGridFrame& grid = da_light_grid_frame();
    b.falloff.set(ps_r__light_falloff, ps_r__light_falloff_core, ps_r__light_falloff_gain, 0.f);
    b.inner = grid.inner;
    b.outer = grid.outer;
    // Live while the global illumination keeps it (it ran this frame, before the reflections).
    b.cache[0] = rt && rt->gi_cache && !rt->gi_cache_clear && da_rt_tier().gi_cache && rt->gi_ran == Device.dwFrame ? 1u : 0u;
    inputs[14] = da_light_grid_lights();
    inputs[15] = da_light_grid_cells();
}

DaRtAddress da_rt_cache_address(const DaRtTargets* rt) { return rt && rt->gi_cache ? da_rt_address(rt->gi_cache) : 0; }

// The view of r__rt_debug that shows the reflections, which are traced after the scene is combined.
constexpr int kDebugReflections = 3;

// Shows a target of the frame in a target of its own: the shown one's memory may be another's when the view is drawn.
void da_rt_debug_trace(CRenderTarget& t, DaRtTargets& rt)
{
    if (!ps_r__rt_debug || !g_rt_passes.debug || !da_rt_scene_ready())
        return;
    // A view whose target this renderer lacks shows nothing.
    const ref_rt* source = nullptr;
    switch (ps_r__rt_debug)
    {
    case 1: source = &rt.sun; break;
    case kDebugReflections: source = &rt.refl; break;
    case 5: source = &rt.gloss; break;
    case 6:
    case 7:
    case 9: source = &rt.gi; break;
    case 8: source = &rt.lamps; break;
    default: break;
    }
    if ((source && !*source) || (ps_r__rt_debug == 2 && !DaRtAccess::ao_target(t)))
        return;
    if (!rt.debug)
        rt.debug.create("$user$rt_debug", rt.width, rt.height, gvk::FMT_A16B16G16R16F, 1, {CRT::CreateUAV});
    if (!rt.debug || !rt.debug->pUAView)
        return;
    DaRtDebugConstants c{};
    c.view = da_rt_view(0);
    c.debug[0] = u32(ps_r__rt_debug);
    c.debug[1] = da_rt_lamp_rays();
    gvk::ShaderResourceView* inputs[9] = {da_rt_srv(rt.sun), da_rt_srv(DaRtAccess::ao_target(t)), da_rt_srv(rt.refl),
        da_rt_srv(da_rt_depth(t)), da_rt_srv(t.rt_Color), da_rt_srv(rt.gloss), da_rt_srv(rt.gi), da_rt_srv(rt.lamps),
        da_rt_srv(t.rt_Position)};
    gvk::UnorderedAccessView* output = rt.debug->pUAView;
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    DaRtDispatch d;
    d.pipeline = g_rt_passes.debug;
    d.constants = &c;
    d.constants_size = sizeof(c);
    d.scene = scene.tlas;
    d.inputs = inputs;
    d.input_count = 9;
    d.outputs = &output;
    d.output_count = 1;
    for (u32 i = 0; i < da_rt_max_tables; ++i)
        d.tables[i] = scene.tables[i];
    d.groups_x = da_rt_groups(rt.width);
    d.groups_y = da_rt_groups(rt.height);
    DaRtSection section;
    if (section)
        da_rt_require_geometry(section);
    if (section && section.dispatch(d))
        rt.debug_frame = Device.dwFrame;
}
} // namespace

void da_rt_debug_pass()
{
    DaRtTargets* rt = da_rt_targets();
    if (rt && frame_target() && ps_r__rt_debug != kDebugReflections)
        da_rt_debug_trace(*frame_target(), *rt);
}

const DaRtTier& da_rt_tier_of(u32 quality) { return g_rt_tiers->tiers[std::min(quality, 3u)]; }

bool da_rt_gloss_ran()
{
    const DaRtTargets* rt = da_rt_targets();
    return rt && rt->gloss_ran == Device.dwFrame;
}

bool da_rt_gi_ran()
{
    const DaRtTargets* rt = da_rt_targets();
    return rt && rt->gi_ran == Device.dwFrame;
}

namespace
{
struct DaRtGuideConstants
{
    DaRtView view;
};

// The filters' guide of this frame (rt/rt_guide.hlsl), written by the first pass that asks for it once the G-buffer is
// final; null when it cannot be made.
gvk::ShaderResourceView* da_rt_guide(DaRtSection& section, DaRtTargets& rt)
{
    if (rt.guide_frame == Device.dwFrame)
        return da_rt_srv(rt.guide);
    if (!rt.guide || !rt.guide->pUAView || !g_rt_passes.guide)
        return nullptr;
    CRenderTarget& t = *frame_target();
    DaRtGuideConstants c{};
    c.view = da_rt_view(0);
    gvk::ShaderResourceView* inputs[2] = {da_rt_srv(da_rt_depth(t)), da_rt_srv(t.rt_Position)};
    gvk::UnorderedAccessView* output = rt.guide->pUAView;
    DaRtDispatch d;
    d.pipeline = g_rt_passes.guide;
    d.constants = &c;
    d.constants_size = sizeof(c);
    d.inputs = inputs;
    d.input_count = 2;
    d.outputs = &output;
    d.output_count = 1;
    d.groups_x = da_rt_groups(rt.width);
    d.groups_y = da_rt_groups(rt.height);
    if (!section.dispatch(d))
        return nullptr;
    rt.guide_frame = Device.dwFrame;
    return da_rt_srv(rt.guide);
}
} // namespace

void da_rt_passes_create()
{
    DaRtPasses& p = g_rt_passes;
    if (p.made)
        return;
    p.made = true;
    const DaDxcDefine direct{"RT_SUN_DIRECT", nullptr};
    const DaDxcDefine settled{"RT_SUN_SETTLED", nullptr};
    const DaDxcDefine first{"RT_ATROUS_FIRST", nullptr};
    const DaDxcDefine half{"RT_AO_HALF", nullptr};
    p.sun = da_rt_pipeline("rt/rt_sun_shadow.hlsl", "main", &settled, 1);
    p.sun_direct = da_rt_pipeline("rt/rt_sun_shadow.hlsl", "main", &direct, 1);
    p.temporal = da_rt_pipeline("rt/rt_temporal.hlsl", "main");
    p.atrous_first = da_rt_pipeline("rt/rt_atrous.hlsl", "main", &first, 1);
    p.atrous_last = da_rt_pipeline("rt/rt_atrous.hlsl", "main");
    p.ao_half = da_rt_pipeline("rt/rt_ao.hlsl", "main", &half, 1);
    const DaDxcDefine interleaved{"RT_AO_INTERLEAVED", nullptr};
    p.ao_interleaved = da_rt_pipeline("rt/rt_ao.hlsl", "main", &interleaved, 1);
    p.ao_temporal = da_rt_pipeline("rt/rt_ao_temporal.hlsl", "main");
    p.guide = da_rt_pipeline("rt/rt_guide.hlsl", "main");
    p.ao_upsample = da_rt_pipeline("rt/rt_ao_upsample.hlsl", "main");
    p.ao_filter = da_rt_pipeline("rt/rt_ao_filter.hlsl", "main");
    p.reflections = da_rt_pipeline("rt/rt_reflections.hlsl", "main");
    p.gloss = da_rt_pipeline("rt/rt_gloss.hlsl", "main");
    p.gloss_temporal = da_rt_pipeline("rt/rt_gloss_temporal.hlsl", "main");
    p.gi = da_rt_pipeline("rt/rt_gi.hlsl", "main");
    p.gi_temporal = da_rt_pipeline("rt/rt_gi_temporal.hlsl", "main");
    p.gi_filter = da_rt_pipeline("rt/rt_gi_filter.hlsl", "main");
    p.lamps = da_rt_pipeline("rt/rt_light_shadow.hlsl", "main");
    p.air_lamps = da_rt_pipeline("rt/rt_air_lamps.hlsl", "main");
    p.gi_cache = da_rt_pipeline("rt/rt_gi_cache.hlsl", "main");
    p.debug = da_rt_pipeline("rt/rt_debug.hlsl", "main");
    p.ready[u32(RtEffect::Shadows)] = p.guide && p.sun && p.sun_direct && p.temporal && p.atrous_first && p.atrous_last;
    p.ready[u32(RtEffect::AO)] = p.guide && p.ao_interleaved && p.ao_temporal && p.ao_half && p.temporal && p.ao_upsample && p.ao_filter;
    p.ready[u32(RtEffect::Reflections)] = p.reflections;
    p.ready[u32(RtEffect::GI)] = p.guide && p.gi && p.gi_temporal && p.gi_filter;
    Msg("* [rt] passes: reflections %s (glossy surfaces %s), sun shadows %s, occlusion %s, global illumination %s",
        p.ready[u32(RtEffect::Reflections)] ? "ok" : "failed", p.gloss && p.gloss_temporal ? "ok" : "failed",
        p.ready[u32(RtEffect::Shadows)] ? "ok" : "failed", p.ready[u32(RtEffect::AO)] ? "ok" : "failed",
        p.ready[u32(RtEffect::GI)] ? "ok" : "failed");
}

void da_rt_passes_destroy()
{
    g_rt_passes = {};
}

bool da_rt_pass_ready(RtEffect effect) { return effect < RtEffect::Count && g_rt_passes.ready[u32(effect)]; }

// False: this frame's mask was not made.
static bool da_rt_trace_sun()
{
    DaRtTargets* rt = da_rt_targets();
    CRenderTarget& t = *frame_target();
    const DaRtTier& tier = da_rt_tier();
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    const u32 frame = Device.dwFrame;
    const bool history = tier.sun_filter && rt->sun_frame + 1 == frame && !da_history_reset();
    const u32 cur = rt->sun_current, prev = cur ^ 1u;

    DaRtSection section;
    if (!section)
        return false;
    da_rt_require_geometry(section);
    gvk::ShaderResourceView* depth = da_rt_srv(da_rt_depth(t));
    gvk::ShaderResourceView* position = da_rt_srv(t.rt_Position);
    const u32 gx = da_rt_groups(Device.dwRenderWidth), gy = da_rt_groups(Device.dwRenderHeight);
    const auto run = [&](CGpuTimers::Slot slot, DaRtPipeline pipeline, const void* constants, u32 size,
                         gvk::ShaderResourceView* const* inputs, u32 input_count, gvk::UnorderedAccessView* output, bool traces) {
        CGpuTimerScope part(slot);
        DaRtDispatch d;
        d.pipeline = pipeline;
        d.constants = constants;
        d.constants_size = size;
        d.inputs = inputs;
        d.input_count = input_count;
        d.outputs = &output;
        d.output_count = 1;
        if (traces)
        {
            d.scene = scene.tlas;
            for (u32 i = 0; i < da_rt_max_tables; ++i)
                d.tables[i] = scene.tables[i];
        }
        d.groups_x = gx;
        d.groups_y = gy;
        return section.dispatch(d);
    };

    const RtSunLook& look = *g_rt_sun_look;
    DaRtSunConstants sun{};
    sun.view = da_rt_view(history ? kViewHistoryValid : 0u);
    // TMax, rays a pixel inside the disc (0: one, unjittered), normal offset base and per metre of depth.
    sun.params.set(look.reach, tier.sun_jitter ? float(tier.sun_rays) : 0.f, look.offset, look.offset_per_metre);
    sun.view.sun.w = tier.sun_jitter ? look.disc : 0.f;
    gvk::ShaderResourceView* trace_in[3] = {depth, position, da_rt_srv(rt->sun_hist[prev])};
    if (!tier.sun_filter)
    {
        // Low: the hard shadow straight into the mask.
        rt->sun_frame = u32(-2);
        return run(CGpuTimers::RtSunTrace, g_rt_passes.sun_direct, &sun, sizeof(sun), trace_in, 2, rt->sun->pUAView, true);
    }
    if (!run(CGpuTimers::RtSunTrace, g_rt_passes.sun, &sun, sizeof(sun), trace_in, 3, rt->sun_raw->pUAView, true))
        return false;

    DaRtTemporalConstants temporal{};
    temporal.view = sun.view;
    temporal.temporal.set(float(Device.dwRenderWidth), float(Device.dwRenderHeight), 1.f, look.history_frames);
    temporal.temporal2.set(look.least_fresh, 0.f, look.clip_widening, look.moving_fresh);
    gvk::ShaderResourceView* temporal_in[4] = {da_rt_srv(rt->sun_raw), da_rt_srv(rt->sun_hist[prev]), da_rt_srv(t.rt_Velocity), depth};
    if (!run(CGpuTimers::RtSunTemporal, g_rt_passes.temporal, &temporal, sizeof(temporal), temporal_in, 4, rt->sun_hist[cur]->pUAView, false))
        return false;

    gvk::ShaderResourceView* guide = da_rt_guide(section, *rt);
    if (!guide)
        return false;
    DaRtAtrousConstants atrous{};
    atrous.view = sun.view;
    // Step, the disc's tangent (the penumbra per metre of occluder distance), plane tolerance, normals.
    atrous.atrous.set(1.f, look.disc, look.filter_plane, look.filter_normal);
    gvk::ShaderResourceView* first_in[2] = {da_rt_srv(rt->sun_hist[cur]), guide};
    if (!run(CGpuTimers::RtSunFilter1, g_rt_passes.atrous_first, &atrous, sizeof(atrous), first_in, 2, rt->sun_raw->pUAView, false))
        return false;
    atrous.atrous.x = 2.f;
    gvk::ShaderResourceView* last_in[2] = {da_rt_srv(rt->sun_raw), guide};
    if (!run(CGpuTimers::RtSunFilter2, g_rt_passes.atrous_last, &atrous, sizeof(atrous), last_in, 2, rt->sun->pUAView, false))
        return false;
    rt->sun_frame = frame;
    rt->sun_current = prev;
    return true;
}

void da_rt_sun_pass(CBackend& cmd_list)
{
    if (!da_rt_live(RtEffect::Shadows))
        return;
    // No sun pass this frame (render_sun's own test): nothing reads the traced shadow.
    const light* sun_light = static_cast<light*>(RImplementation.Lights.sun._get());
    if (!sun_light || !ps_r2_ls_flags.test(R2FLAG_SUN) || RImplementation.o.sunstatic ||
        u_diffuse2s(sun_light->color.r, sun_light->color.g, sun_light->color.b) <= EPS)
        return;
    CGpuTimerScope gpu(CGpuTimers::RtSun);
    // The sun's pass reads the mask whatever became of it: nothing is in shadow by it then.
    if (!da_rt_trace_sun())
        cmd_list.ClearRT(da_rt_targets()->sun, Fcolor{1.f, 1.f, 1.f, 1.f});
}

bool da_rt_ao_pass(CBackend& cmd_list)
{
    UNUSED(cmd_list);
    if (!da_rt_live(RtEffect::AO))
        return false;
    DaRtTargets* rt = da_rt_targets();
    CRenderTarget& t = *frame_target();
    const DaRtTier& tier = da_rt_tier();
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    const u32 frame = Device.dwFrame;
    const bool history = rt->ao_frame + 1 == frame && !da_history_reset();
    const u32 cur = rt->ao_current, prev = cur ^ 1u;
    const u32 tw = rt->ao_width, th = rt->ao_height;
    const float scale = rt->ao_half ? 2.f : 1.f;

    CGpuTimerScope gpu(CGpuTimers::RtAO);
    bool traced = false;
    {
        DaRtSection section;
        if (!section)
            return false;
        da_rt_require_geometry(section);
        gvk::ShaderResourceView* depth = da_rt_srv(da_rt_depth(t));
        const auto run = [&](CGpuTimers::Slot slot, DaRtPipeline pipeline, const void* constants, u32 size,
                             gvk::ShaderResourceView* const* inputs, u32 input_count, gvk::UnorderedAccessView* output, u32 w, u32 h,
                             bool traces) {
            CGpuTimerScope part(slot);
            DaRtDispatch d;
            d.pipeline = pipeline;
            d.constants = constants;
            d.constants_size = size;
            d.inputs = inputs;
            d.input_count = input_count;
            d.outputs = &output;
            d.output_count = 1;
            if (traces)
            {
                d.scene = scene.tlas;
                for (u32 i = 0; i < da_rt_max_tables; ++i)
                    d.tables[i] = scene.tables[i];
            }
            d.groups_x = da_rt_groups(w);
            d.groups_y = da_rt_groups(h);
            return section.dispatch(d);
        };
        DaRtAoConstants ao{};
        ao.view = da_rt_view(history ? kViewHistoryValid : 0u);
        ao.params.set(tier.ao_reach, g_rt_occlusion_look->trunk_height, float(tw), float(th));
        gvk::ShaderResourceView* trace_in[2] = {depth, da_rt_srv(t.rt_Position)};
        DaRtTemporalConstants temporal{};
        temporal.view = ao.view;
        temporal.temporal.set(float(tw), float(th), scale, tier.ao_frames);
        temporal.temporal2.set(1.f / tier.ao_frames, 1.f, g_rt_occlusion_look->clip_widening, 0.f);
        gvk::ShaderResourceView* temporal_in[4] = {da_rt_srv(rt->ao_raw), da_rt_srv(rt->ao_hist[prev]), da_rt_srv(t.rt_Velocity), depth};
        // High and Ultra: one pixel of each 2x2 block a frame, rebuilt at full resolution straight into the GTAO target.
        if (!rt->ao_half)
        {
            const u32 hw = (tw + 1) / 2, hh = (th + 1) / 2;
            ao.params.set(tier.ao_reach, g_rt_occlusion_look->trunk_height, float(hw), float(hh));
            DaRtTemporalConstants at{};
            at.view = ao.view;
            at.temporal.set(float(hw), float(hh), 0.f, tier.ao_frames);
            at.temporal2.set(1.f / tier.ao_frames, g_rt_occlusion_look->clip_widening, 0.f, 0.f);
            gvk::ShaderResourceView* at_in[4] = {da_rt_srv(rt->ao_raw), da_rt_srv(rt->ao_hist[prev]), da_rt_srv(t.rt_Velocity),
                da_rt_guide(section, *rt)};
            traced = at_in[3] && run(CGpuTimers::RtAoTrace, g_rt_passes.ao_interleaved, &ao, sizeof(ao), trace_in, 2, rt->ao_raw->pUAView, hw, hh, true);
            if (traced)
            {
                CGpuTimerScope part(CGpuTimers::RtAoTemporal);
                gvk::UnorderedAccessView* at_out[2] = {rt->ao_hist[cur]->pUAView, DaRtAccess::gtao_target(t)->pUAView};
                DaRtDispatch d;
                d.pipeline = g_rt_passes.ao_temporal;
                d.constants = &at;
                d.constants_size = sizeof(at);
                d.inputs = at_in;
                d.input_count = 4;
                d.outputs = at_out;
                d.output_count = 2;
                d.groups_x = da_rt_groups(tw);
                d.groups_y = da_rt_groups(th);
                traced = section.dispatch(d);
            }
        }
        else
        {
            DaRtUpsampleConstants upsample{};
            upsample.view = ao.view;
            upsample.upsample.set(float(tw), float(th), scale, 0.f);
            gvk::ShaderResourceView* upsample_in[2] = {da_rt_srv(rt->ao_hist[cur]), depth};
            // Low and Medium: half resolution, accumulated, then brought up.
            traced = run(CGpuTimers::RtAoTrace, g_rt_passes.ao_half, &ao, sizeof(ao), trace_in, 2, rt->ao_raw->pUAView, tw, th, true) &&
                run(CGpuTimers::RtAoTemporal, g_rt_passes.temporal, &temporal, sizeof(temporal), temporal_in, 4,
                    rt->ao_hist[cur]->pUAView, tw, th, false) &&
                run(CGpuTimers::RtAoUpsample, g_rt_passes.ao_upsample, &upsample, sizeof(upsample), upsample_in, 2, DaRtAccess::gtao_target(t)->pUAView, Device.dwRenderWidth,
                    Device.dwRenderHeight, false);
        }
        // The guided filter (gtao.h) from rt_gtao into the AO target, its quads' moments once a group (rt_ao_filter.hlsl).
        if (traced)
        {
            DaRtAoFilterConstants fc{};
            fc.view = ao.view;
            gvk::ShaderResourceView* filter_in[1] = {da_rt_srv(DaRtAccess::gtao_target(t))};
            traced = run(CGpuTimers::RtAoFilter, g_rt_passes.ao_filter, &fc, sizeof(fc), filter_in, 1, DaRtAccess::ao_target(t)->pUAView,
                Device.dwRenderWidth, Device.dwRenderHeight, false);
        }
    }
    if (!traced)
        return false;
    rt->ao_frame = frame;
    rt->ao_current = prev;
    return true;
}

namespace
{
// The glossy reflections run this frame: Medium and up, the renderer started with their targets.
bool da_rt_gloss_wanted(const DaRtTargets* rt)
{
    return rt && rt->gloss && rt->gloss_scene && da_rt_live(RtEffect::Reflections) && da_rt_tier().gloss &&
        g_rt_passes.gloss && g_rt_passes.gloss_temporal;
}

// The global illumination runs this frame.
bool da_rt_gi_wanted(const DaRtTargets* rt) { return rt && rt->gi && da_rt_live(RtEffect::GI); }
} // namespace

const ref_rt* da_rt_gloss_scene_target()
{
    DaRtTargets* rt = da_rt_targets();
    if (!da_rt_gloss_wanted(rt))
        return nullptr;
    rt->gloss_scene_frame = Device.dwFrame;
    return &rt->gloss_scene;
}

void da_rt_gloss_pass(CBackend& cmd_list)
{
    DaRtTargets* rt = da_rt_targets();
    const u32 frame = Device.dwFrame;
    // The previous frame's linear colour is what the screen answers with: without it the frame keeps the cube.
    if (!da_rt_gloss_wanted(rt) || rt->gloss_scene_frame + 1 != frame)
        return;
    CRenderTarget& t = *frame_target();
    const DaRtTier& tier = da_rt_tier();
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    const bool history = rt->gloss_frame + 1 == frame && !da_history_reset();
    const u32 cur = rt->gloss_current, prev = cur ^ 1u;

    DaRtGlossConstants c{};
    c.view = da_rt_view(0);
    c.shade = da_rt_shade();
    const float pixel_angle = 2.f * c.view.proj.z * c.view.size.w;
    // A glossy surface's image is blurred by its roughness: a shorter reach, no alpha-tested crowns in the rays (the
    // screen-space march still finds those on screen) and a shorter march than the water's mirror needs.
    c.refl.set(std::min({tier.refl_reach, g_rt_gloss_look->reach, std::max(c.shade.fog_params.z, g_rt_reflection_look->least_reach)}),
        pixel_angle, g_rt_reflection_look->screen_edge, tier.refl_sun_rays ? 1.f : 0.f);
    // Ultra's rays see the crowns too.
    c.mask[0] = tier.gloss_foliage ? 0xFFu : 0xFBu;
    c.mask[1] = std::min(tier.refl_steps, g_rt_gloss_look->steps);
    c.mask[2] = rt->gloss_width;
    c.mask[3] = rt->gloss_height;
    c.gloss.set(g_gloss_look->least, g_gloss_look->full, g_gloss_look->spread, 1.f);
    da_rt_cloud_constants(c.clouds, c.clouds2, c.cloud_map);
    DaRtLitInputs trace_in = {da_rt_srv(da_rt_depth(t)), da_rt_srv(t.rt_Position), da_rt_srv(t.rt_Color),
        da_rt_srv(rt->gloss_scene), da_rt_srv(rt->t_env0), da_rt_srv(rt->t_env1), da_rt_srv(rt->t_sky0), da_rt_srv(rt->t_sky1),
        da_rt_srv(rt->t_clouds)};
    da_rt_bind_lights(c.lights, trace_in, rt);
    gvk::UnorderedAccessView* trace_out[2] = {rt->gloss_raw->pUAView, rt->gloss_dist->pUAView};

    DaRtGlossTemporalConstants tc{};
    tc.view = da_rt_view(history ? kViewHistoryValid : 0u);
    tc.temporal.set(float(rt->gloss_width), float(rt->gloss_height), g_gloss_look->least, g_rt_gloss_look->clip);
    tc.temporal2.set(g_rt_gloss_look->least_fresh, 0.f, 0.f, 0.f);
    gvk::ShaderResourceView* temporal_in[6] = {da_rt_srv(rt->gloss_raw), da_rt_srv(rt->gloss_dist), da_rt_srv(rt->gloss_hist[prev]),
        da_rt_srv(da_rt_depth(t)), da_rt_srv(t.rt_Position), da_rt_srv(t.rt_Color)};
    gvk::UnorderedAccessView* temporal_out[2] = {rt->gloss_hist[cur]->pUAView, rt->gloss->pUAView};

    bool done;
    {
        CGpuTimerScope gpu(CGpuTimers::RtGloss);
        trace_in[kMarchRange] = da_hzb_range(cmd_list);
        if (!trace_in[kMarchRange])
            return;
        DaRtSection section;
        if (!section)
            return;
        da_rt_require_geometry(section);
        DaRtDispatch d;
        d.pipeline = g_rt_passes.gloss;
        d.constants = &c;
        d.constants_size = sizeof(c);
        d.scene = scene.tlas;
        d.inputs = trace_in.data();
        d.input_count = da_rt_max_inputs;
        d.outputs = trace_out;
        d.output_count = 2;
        for (u32 i = 0; i < da_rt_max_tables; ++i)
            d.tables[i] = scene.tables[i];
        d.raw_output = da_rt_cache_address(rt);
        d.groups_x = da_rt_groups(rt->gloss_width);
        d.groups_y = da_rt_groups(rt->gloss_height);
        {
            CGpuTimerScope part(CGpuTimers::RtGlossTrace);
            done = section.dispatch(d);
        }
        DaRtDispatch u;
        u.pipeline = g_rt_passes.gloss_temporal;
        u.constants = &tc;
        u.constants_size = sizeof(tc);
        u.inputs = temporal_in;
        u.input_count = 6;
        u.outputs = temporal_out;
        u.output_count = 2;
        u.groups_x = da_rt_groups(Device.dwRenderWidth);
        u.groups_y = da_rt_groups(Device.dwRenderHeight);
        CGpuTimerScope part(CGpuTimers::RtGlossTemporal);
        done = done && section.dispatch(u);
    }
    if (!done)
        return;
    rt->gloss_frame = frame;
    rt->gloss_current = prev;
    rt->gloss_ran = frame;
}

void da_rt_gi_pass(CBackend& cmd_list)
{
    UNUSED(cmd_list);
    DaRtTargets* rt = da_rt_targets();
    const u32 frame = Device.dwFrame;
    if (!da_rt_gi_wanted(rt))
        return;
    CRenderTarget& t = *frame_target();
    const DaRtTier& tier = da_rt_tier();
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    const RtIndirectLook& look = *g_rt_indirect_look;
    const bool history = rt->gi_frame + 1 == frame && !da_history_reset();
    const u32 cur = rt->gi_current, prev = cur ^ 1u;
    // The lights this frame gathered (the sun's and the lamps' diffuse, before the combine) and the albedo: what leaves a
    // hit the screen shows.
    const bool accumulated = t.rt_Accumulator && t.rt_Color;

    DaRtGiConstants c{};
    c.view = da_rt_view(0);
    c.shade = da_rt_shade();
    const float pixel_angle = 2.f * c.view.proj.z * c.view.size.w;
    // Reach, cone spread per metre, the screen's edge band, the hits' own sun rays.
    c.refl.set(tier.gi_reach, pixel_angle, g_rt_reflection_look->screen_edge, 1.f);
    // The world but the crowns and the player's own shadow model (the rays leave the ground around him); the tier's
    // canopy test lets the crowns' cards dim what passes them.
    c.mask[0] = 0x7Bu;
    c.mask[1] = tier.gi_rays;
    c.mask[2] = rt->gi_width;
    c.mask[3] = rt->gi_height;
    c.gi.set(1.f, accumulated ? 1.f : 0.f, 0.f, look.glow);
    c.gi2.set(tier.gi_foliage ? look.canopy : 1.f, look.canopy_reach, 0.f, 0.f);
    da_rt_cloud_constants(c.clouds, c.clouds2, c.cloud_map);
    // The world cache of the traced light (raytracing.md 3.15): cleared when made and for every new scene, else written by
    // this pass's rays and pixels and resolved after it.
    const bool cache = rt->gi_cache && tier.gi_cache && g_rt_passes.gi_cache;
    // A pause of the global illumination (switched off, a quality without the cache, a cut) leaves cells of another
    // light: they go too.
    const bool cache_clear = cache && (rt->gi_cache_clear || rt->gi_cache_epoch != da_rt_scene_epoch() || rt->gi_ran + 1 != frame ||
        da_history_reset());
    if (cache_clear)
        rt->gi_cache_clear = true;
    // z: the hits the screen does not show feed the cache.
    c.gi2.z = cache && !cache_clear ? 1.f : 0.f;
    gvk::ShaderResourceView* depth = da_rt_srv(da_rt_depth(t));
    gvk::ShaderResourceView* position = da_rt_srv(t.rt_Position);
    DaRtLitInputs trace_in = {depth, position, accumulated ? da_rt_srv(t.rt_Accumulator) : nullptr,
        da_rt_srv(rt->t_env0), da_rt_srv(rt->t_env1), da_rt_srv(rt->t_clouds), da_rt_srv(rt->t_sky0), da_rt_srv(rt->t_sky1),
        accumulated ? da_rt_srv(t.rt_Color) : nullptr};
    da_rt_bind_lights(c.lights, trace_in, rt);
    c.lights.cache[0] = cache && !cache_clear ? 1u : 0u;
    gvk::UnorderedAccessView* trace_out[3] = {rt->gi_raw->pUAView, rt->gi_z->pUAView, cache ? rt->gi_cache_uav : nullptr};

    DaRtGiTemporalConstants tc{};
    tc.view = da_rt_view(history ? kViewHistoryValid : 0u);
    tc.temporal.set(float(rt->gi_width), float(rt->gi_height), 1.f, tier.gi_frames);
    // w: the filtered light of the pixels goes to the world cache of the traced light.
    tc.temporal2.set(look.least_fresh, look.clip, look.own_sample, cache && !cache_clear ? 1.f : 0.f);
    gvk::ShaderResourceView* temporal_in[8] = {da_rt_srv(rt->gi_raw), da_rt_srv(rt->gi_z), da_rt_srv(rt->gi_hist[prev]),
        da_rt_srv(rt->gi_aux[prev]), depth, position, da_rt_srv(t.rt_Velocity), nullptr};
    gvk::UnorderedAccessView* temporal_out[3] = {rt->gi_hist[cur]->pUAView, rt->gi_aux[cur]->pUAView, cache ? rt->gi_cache_uav : nullptr};

    bool done;
    {
        CGpuTimerScope gpu(CGpuTimers::RtGI);
        DaRtSection section;
        if (!section)
            return;
        da_rt_require_geometry(section);
        gvk::ShaderResourceView* guide = da_rt_guide(section, *rt);
        if (!guide)
            return;
        temporal_in[7] = guide;
        DaRtCacheConstants cc{};
        cc.cache[0] = kRtGiCacheCells;
        cc.blend.set(look.cache_fresh, look.cache_life, 0.f, 0.f);
        const auto cache_pass = [&](bool clear) {
            CGpuTimerScope part(CGpuTimers::RtGiCache);
            cc.cache[1] = clear ? 1u : 0u;
            DaRtDispatch k;
            k.pipeline = g_rt_passes.gi_cache;
            k.constants = &cc;
            k.constants_size = sizeof(cc);
            k.raw_output = da_rt_cache_address(rt);
            k.groups_x = (kRtGiCacheCells + 63) / 64;
            const bool ok = section.dispatch(k);
            section.barrier();
            return ok;
        };
        if (cache_clear && cache_pass(true))
        {
            rt->gi_cache_clear = false;
            rt->gi_cache_epoch = da_rt_scene_epoch();
        }
        DaRtDispatch d;
        d.pipeline = g_rt_passes.gi;
        d.constants = &c;
        d.constants_size = sizeof(c);
        d.scene = scene.tlas;
        d.inputs = trace_in.data();
        d.input_count = da_rt_max_inputs;
        d.outputs = trace_out;
        d.output_count = 3;
        for (u32 i = 0; i < da_rt_max_tables; ++i)
            d.tables[i] = scene.tables[i];
        d.raw_output = cache ? da_rt_cache_address(rt) : 0;
        d.groups_x = da_rt_groups(rt->gi_width);
        d.groups_y = da_rt_groups(rt->gi_height);
        {
            CGpuTimerScope part(CGpuTimers::RtGiTrace);
            done = section.dispatch(d);
        }
        // The trace read the cache and added its hits' light; the temporal pass adds the pixels'.
        if (cache)
            section.barrier();
        DaRtDispatch u;
        u.pipeline = g_rt_passes.gi_temporal;
        u.constants = &tc;
        u.constants_size = sizeof(tc);
        u.inputs = temporal_in;
        u.input_count = 8;
        u.outputs = temporal_out;
        u.output_count = 3;
        u.groups_x = da_rt_groups(Device.dwRenderWidth);
        u.groups_y = da_rt_groups(Device.dwRenderHeight);
        {
            CGpuTimerScope part(CGpuTimers::RtGiTemporal);
            done = done && section.dispatch(u);
        }
        // What the frame added into the cache's light, before the reflections and the next frame read it.
        if (done && cache && !rt->gi_cache_clear)
        {
            section.barrier();
            cache_pass(false);
        }
        // The a-trous passes, steps 1, 2, 4 (the tier's count): the history into the result, through the spare.
        const u32 passes = std::max(tier.gi_filter, 1u);
        gvk::ShaderResourceView* source = da_rt_srv(rt->gi_hist[cur]);
        for (u32 i = 0; i < passes && done; ++i)
        {
            // The last pass writes the result; before it, the result and the spare take turns.
            const bool last = i + 1 == passes;
            const ref_rt& target = last ? rt->gi : ((passes - i) % 2 ? rt->gi : rt->gi_tmp);
            DaRtGiFilterConstants fc{};
            fc.view = tc.view;
            fc.filter.set(float(1u << i), look.filter_plane, look.filter_normal, look.filter_light);
            gvk::ShaderResourceView* filter_in[3] = {source, da_rt_srv(rt->gi_aux[cur]), guide};
            gvk::UnorderedAccessView* filter_out = target->pUAView;
            DaRtDispatch f;
            f.pipeline = g_rt_passes.gi_filter;
            f.constants = &fc;
            f.constants_size = sizeof(fc);
            f.inputs = filter_in;
            f.input_count = 3;
            f.outputs = &filter_out;
            f.output_count = 1;
            f.groups_x = da_rt_groups(Device.dwRenderWidth);
            f.groups_y = da_rt_groups(Device.dwRenderHeight);
            CGpuTimerScope part(CGpuTimers::Slot(CGpuTimers::RtGiFilter1 + std::min(i, 2u)));
            done = section.dispatch(f);
            source = da_rt_srv(target);
        }
    }
    if (!done)
        return;
    rt->gi_frame = frame;
    rt->gi_current = prev;
    rt->gi_ran = frame;
}

void da_rt_lamps_select(xr_vector<light*>& shadowed, const xr_vector<light*>& unshadowed, xr_vector<light*>& traced)
{
    traced.clear();
    g_rt_lamps.count = 0;
    g_rt_lamps.traced = false;
    g_rt_lamps.frame = Device.dwFrame;
    const DaRtTargets* rt = da_rt_targets();
    if (!da_rt_scene_ready() || !rt || !rt->lamps || !g_rt_passes.lamps || !da_rt_live(RtEffect::Shadows))
        return;
    // The owners, each once (a point lamp's faces go together), shadowed or not, with what keeps a shadowed one on its
    // map: the plants cast into it and are no part of the scene; a sphere reaching past the characters the
    // scene traces round the camera (they would cast into it no more). An unshadowed lamp had no shadow at all: the
    // rays only add one.
    struct Owner
    {
        light* L;
        float score;
        bool keep;
        bool unshadowed;
    };
    static xr_vector<Owner> owners;
    owners.clear();
    const Fvector& eye = Device.vCameraPosition;
    const float reach = da_rt_tier().characters_radius;
    const auto owner_of = [](light* f) { return f->omnipart_owner ? f->omnipart_owner : f; };
    const auto entry = [&](light* L, bool shadowed_lamp) -> Owner& {
        auto it = std::find_if(owners.begin(), owners.end(), [L](const Owner& o) { return o.L == L; });
        if (it != owners.end())
            return *it;
        const float d = L->position.distance_to(eye);
        owners.push_back({L, std::max(d - L->range, 0.f), shadowed_lamp && d + L->range > reach, !shadowed_lamp});
        return owners.back();
    };
    for (light* f : shadowed)
    {
        Owner& o = entry(owner_of(f), true);
        if (da_veg_light_casts(f))
            o.keep = true;
    }
    for (light* f : unshadowed)
        entry(owner_of(f), false);

    // The array holds the lamps of the quality the renderer started with (a higher one waits for the restart).
    const u32 wanted = std::min(da_rt_tier().lamps_max, rt->lamp_slices * 4);
    if (!wanted)
        return;
    owners.erase(std::remove_if(owners.begin(), owners.end(), [](const Owner& o) { return o.keep; }), owners.end());
    std::sort(owners.begin(), owners.end(), [](const Owner& a, const Owner& b) {
        return a.score != b.score ? a.score < b.score : std::less<light*>()(a.L, b.L);
    });
    if (owners.size() > wanted)
        owners.resize(wanted);
    if (owners.empty())
        return;
    for (const Owner& o : owners)
    {
        g_rt_lamps.unshadowed[g_rt_lamps.count] = o.unshadowed;
        g_rt_lamps.owners[g_rt_lamps.count++] = o.L;
    }
    // The chosen shadowed faces out of the atlas's list (its order kept: the batches read it back to front).
    const auto chosen = [](const light* f) { return da_rt_lamp_slot(f) >= 0; };
    for (light* f : shadowed)
    {
        if (chosen(f))
            traced.push_back(f);
    }
    shadowed.erase(std::remove_if(shadowed.begin(), shadowed.end(), chosen), shadowed.end());
}

int da_rt_lamp_slot(const light* L)
{
    if (!L || g_rt_lamps.frame != Device.dwFrame)
        return -1;
    const light* owner = L->omnipart_owner ? L->omnipart_owner : L;
    for (u32 i = 0; i < g_rt_lamps.count; ++i)
    {
        if (g_rt_lamps.owners[i] == owner)
            return int(i);
    }
    return -1;
}

float da_rt_lamp_fixture(const light& L, bool unshadowed)
{
    const RtLampLook& look = *g_rt_lamp_look;
    return unshadowed ? std::clamp(look.fixture_unshadowed * L.range, look.fixture, look.fixture_most) : look.fixture;
}

u32 da_rt_lamp_rays() { return std::clamp(da_rt_tier().lamp_rays, 1u, 3u); }

gvk::ShaderResourceView* da_rt_lamp_view()
{
    const DaRtTargets* rt = da_rt_targets();
    if (rt && g_rt_lamps.traced && g_rt_lamps.frame == Device.dwFrame)
        return da_rt_srv(rt->lamps);
    return nullptr;
}

void da_rt_lamps_pass(CBackend& cmd_list)
{
    UNUSED(cmd_list);
    DaRtTargets* rt = da_rt_targets();
    if (!rt || !rt->lamps || !g_rt_lamps.count || g_rt_lamps.frame != Device.dwFrame)
        return;
    CRenderTarget& t = *frame_target();
    const DaRtTier& tier = da_rt_tier();
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    gvk::ShaderResourceView* depth = da_rt_srv(da_rt_depth(t));
    gvk::ShaderResourceView* position = da_rt_srv(t.rt_Position);
    gvk::ShaderResourceView* inputs[2] = {depth, position};
    // Every lamp in one dispatch: a pixel loops over the lamps whose reach it is in, the slices of the lamps beyond the
    // count left lit.
    DaRtLampConstants c{};
    c.view = da_rt_view(0);
    for (u32 i = 0; i < g_rt_lamps.count; ++i)
    {
        const light* L = g_rt_lamps.owners[i];
        const float R = std::max(L->range * g_lamp_light->reach, 0.01f);
        c.lamps[i].set(L->position.x, L->position.y, L->position.z, 1.f / (R * R));
        c.info[i].set(tier.lamp_bulb, da_rt_lamp_fixture(*L, g_rt_lamps.unshadowed[i]), L->flags.bNeverDemote ? 1.f : 0.f, 0.f);
    }
    c.count[0] = g_rt_lamps.count;
    c.count[1] = da_rt_lamp_rays();
    c.count[2] = (g_rt_lamps.count + 3) / 4;
    bool done = false;
    {
        CGpuTimerScope gpu(CGpuTimers::RtLamps);
        DaRtSection section;
        if (section)
        {
            da_rt_require_geometry(section);
            gvk::UnorderedAccessView* output = rt->lamps->pUAView;
            DaRtDispatch d;
            d.pipeline = g_rt_passes.lamps;
            d.constants = &c;
            d.constants_size = sizeof(c);
            d.scene = scene.tlas;
            d.inputs = inputs;
            d.input_count = 2;
            d.outputs = &output;
            d.output_count = 1;
            for (u32 i = 0; i < da_rt_max_tables; ++i)
                d.tables[i] = scene.tables[i];
            d.groups_x = da_rt_groups(Device.dwRenderWidth);
            d.groups_y = da_rt_groups(Device.dwRenderHeight);
            done = section.dispatch(d);
        }
    }
    g_rt_lamps.traced = true;
    // Not traced: the lamps light unshadowed rather than through a stale mask (every lamp's two bits its ray count).
    if (!done && rt->lamps->pUAView)
    {
        const u32 lit = 0x55555555u * da_rt_lamp_rays();
        const u32 words[4] = {lit, lit, lit, lit};
        HW.get_context(CHW::IMM_CTX_ID)->ClearUnorderedAccessViewUint(rt->lamps->pUAView, words);
    }
    rt->lamps_frame = Device.dwFrame;
}

bool da_rt_air_lamps_live()
{
    return da_air_lamps_on() && g_rt_passes.air_lamps && da_rt_scene_ready() && da_rt_live(RtEffect::Shadows);
}

void da_rt_air_lamps_pass(const Fvector4& grid, const Fvector4& range, const Fvector4& ray, gvk::UnorderedAccessView* out)
{
    DaRtSection section;
    if (!section)
        return;
    da_rt_require_geometry(section);
    DaRtAirLampConstants c{};
    c.view = da_rt_view(0);
    c.grid = grid;
    c.range = range;
    c.ray = ray;
    DaRtLightBlock lights;
    DaRtLitInputs inputs{};
    da_rt_bind_lights(lights, inputs, nullptr);
    c.falloff = lights.falloff;
    c.inner = lights.inner;
    c.outer = lights.outer;
    const DaRtSceneBinding& scene = da_rt_scene_binding();
    DaRtDispatch d;
    d.pipeline = g_rt_passes.air_lamps;
    d.constants = &c;
    d.constants_size = sizeof(c);
    d.scene = scene.tlas;
    d.inputs = inputs.data();
    d.input_count = u32(inputs.size());
    d.outputs = &out;
    d.output_count = 1;
    for (u32 i = 0; i < da_rt_max_tables; ++i)
        d.tables[i] = scene.tables[i];
    d.groups_x = (u32(grid.x) + 3) / 4;
    d.groups_y = (u32(grid.y) + 3) / 4;
    d.groups_z = (u32(grid.z) + 3) / 4;
    section.dispatch(d);
}

void da_rt_reflections_pass(CBackend& cmd_list)
{
    DaRtTargets* rt = da_rt_targets();
    if (!rt || !frame_target())
        return;
    CRenderTarget& t = *frame_target();
    if (da_rt_live(RtEffect::Reflections))
    {
        // The water surfaces the forward pass will draw, collected now.
        t.phase_water_velocity_collect();
        if (da_rt_reflection_requests(cmd_list, t, *rt))
        {
            const DaRtTier& tier = da_rt_tier();
            const DaRtSceneBinding& scene = da_rt_scene_binding();
            DaRtReflectionConstants c{};
            c.view = da_rt_view(0);
            c.shade = da_rt_shade();
            const float pixel_angle = 2.f * c.view.proj.z * c.view.size.w;
            c.refl.set(std::min(tier.refl_reach, std::max(c.shade.fog_params.z, g_rt_reflection_look->least_reach)), pixel_angle,
                g_rt_reflection_look->screen_edge, tier.refl_sun_rays ? 1.f : 0.f);
            c.mask[0] = tier.refl_foliage ? 0xFFu : 0xFBu;
            c.mask[1] = tier.refl_steps;
            da_rt_cloud_constants(c.clouds, c.clouds2, c.cloud_map);
            DaRtLitInputs inputs = {da_rt_srv(rt->refl_req), da_rt_srv(da_rt_depth(t)), da_rt_srv(t.rt_SSR),
                da_rt_srv(t.rt_LUM_pool[1]), da_rt_srv(rt->t_env0), da_rt_srv(rt->t_env1), da_rt_srv(rt->t_sky0),
                da_rt_srv(rt->t_sky1), da_rt_srv(rt->t_clouds)};
            da_rt_bind_lights(c.lights, inputs, rt);
            gvk::UnorderedAccessView* output = rt->refl->pUAView;
            DaRtDispatch d;
            d.pipeline = g_rt_passes.reflections;
            d.constants = &c;
            d.constants_size = sizeof(c);
            d.scene = scene.tlas;
            d.inputs = inputs.data();
            d.input_count = da_rt_max_inputs;
            d.outputs = &output;
            d.output_count = 1;
            for (u32 i = 0; i < da_rt_max_tables; ++i)
                d.tables[i] = scene.tables[i];
            d.raw_output = da_rt_cache_address(rt);
            d.groups_x = da_rt_groups(Device.dwRenderWidth);
            d.groups_y = da_rt_groups(Device.dwRenderHeight);
            bool traced;
            {
                CGpuTimerScope gpu(CGpuTimers::RtRefl);
                inputs[kMarchRange] = da_hzb_range(cmd_list);
                DaRtSection section;
                if (section)
                    da_rt_require_geometry(section);
                traced = inputs[kMarchRange] && section && section.dispatch(d);
            }
            // The consumers never read a stale mirror: nothing reflected rather than last frame's.
            if (!traced)
            {
                const float zero[4] = {0.f, 0.f, 0.f, 0.f};
                HW.get_context(CHW::IMM_CTX_ID)->ClearUnorderedAccessViewFloat(rt->refl->pUAView, zero);
            }
        }
    }
    if (ps_r__rt_debug == kDebugReflections)
        da_rt_debug_trace(t, *rt);
    if (rt->debug_frame == Device.dwFrame)
        da_rt_debug_blit(cmd_list, t, *rt);
}
} // namespace xray::render
