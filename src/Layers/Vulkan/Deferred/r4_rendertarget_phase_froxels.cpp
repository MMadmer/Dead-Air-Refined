// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The light in the air as a froxel volume, after DOOM Eternal's light scattering (shaders/r3/da_froxel.h,
// docs/dead-air/VOLUMETRIC_LIGHT.md): a grid over the view frustum (the r2_sun_shafts tier sets its density).
//  - phase_froxel_air, after the sun's cascades: every cell's air, thinning with height and drifting with the wind, and
//    the sun it sees through the finest cascade that holds it and the clouds, jittered in depth and filtered over frames.
//  - phase_froxel_lamps, after each batch of the lamps' shadow atlas: the lamps' light in a volume of their own, while
//    their maps are in the atlas. Where the lamps' shadows are rays, one traced pass does all of them instead.
//  - phase_froxel_apply, the lamps done: integrated front to back, with the player's torch, and read at every pixel's
//    depth into the volumetric light target combine_volumetric adds to the scene.

#include "stdafx.h"

#include "Layers/Vulkan/Render/blenders/blender_da_froxel.h"
#include "Layers/Vulkan/Deferred/da_air_lamps.h"
#include "Layers/Vulkan/Deferred/da_lamp_light.h"
#include "Layers/Vulkan/Deferred/da_light_grid.h"
#include "Layers/Vulkan/Deferred/da_light_volumes.h"
#include "Layers/Vulkan/Deferred/da_particle_light.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Deferred/da_vrs.h"
#include "Layers/Vulkan/Render/light.h"
#include "xrCDB/ISpatial.h"
#include "xrCore/Memory/Scratch.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrEngine/da_snow_field.h"

namespace xray::render
{
namespace
{
// The volume by r2_sun_shafts: low, medium, high.
struct AirGrid
{
    std::array<u32, 3> tile{}, slices{}, lamp_tile{}; // render pixels a froxel, slices, render pixels a froxel of the lamps' volume
    float nearest{}, farthest{};

    void Read(const Tuning::Section& in)
    {
        in(tile, "tile", 1u, 256u);
        in(slices, "slices", 1u, 512u);
        in(lamp_tile, "lamp_tile", 1u, 256u);
        in(nearest, "nearest", 0.01f);
        in(farthest, "farthest", nearest + 1.f);
    }
};
const Tuning::Table<AirGrid> g_air_grid{"engine_air_light_grid"};

// The air scatters (and dims) one e-fold of light a path at the eyes of a person on the ground. What it scatters toward the
// eye grows with the sunlit path and levels off by some two paths of lit air: the stock shafts lifted every pixel by the
// strength, a wall at arm's length as much as the horizon, and the same light gathered where the air is deep keeps the
// frame's brightness (measured 7.1 against 8.1 of 255 at noon).
struct AirMedium
{
    float path{}, level{};
    float thinning{}, eyes{}, ground_radius{}; // the air thins by e a `thinning` up from the eyes over the mean ground
    float wisp{}, wisp_share{};
    float drift{}; // of the wind at 10 m: it is the air near the ground
    // Where a local source of wind moves the medium: how long a wisp is followed before it is given up for another, and how
    // fast the air is that breaks the wisps up into small ones.
    float stir_walk{}, stir_breaks{};
    float history{}; // (a swaying crown's shadow must not trail)

    void Read(const Tuning::Section& in)
    {
        in(path, "path", 0.1f);
        in(level, "level");
        in(thinning, "thinning", 0.1f);
        in(eyes, "eyes");
        in(ground_radius, "ground_radius");
        in(wisp, "wisp", 0.1f);
        in(wisp_share, "wisp_share");
        in(drift, "drift");
        in(stir_walk, "stir_walk", 0.01f);
        in(stir_breaks, "stir_breaks", 0.01f);
        in(history, "history", 0.f, 1.f);
    }
    float extinction() const { return 1.f / path; }
    float noise_frequency() const { return 1.f / wisp; }
};
const Tuning::Table<AirMedium> g_air_medium{"engine_air_light"};

struct AirLamps
{
    // The history's share, less in the reach of a lamp that changed; of a froxel sampled every other frame (the traced
    // lamps) as much over two of them.
    float history{}, history_changed{}, history_traced{};
    // What a beam of the stock renderer lit a metre of view depth with, per unit of the lamp's light and radius of the
    // sphere about it: a hundred slices across the sphere adding an eightieth of the light each, times the mean of their
    // noise (tools/qa/render/lamp_air.py). The authored intensities were made against it.
    float beam_gain{};
    float torch_search{};
    float torch_edge{}; // from the cone's edge to its axis: where the beam has its whole light

    void Read(const Tuning::Section& in)
    {
        in(history, "history", 0.f, 1.f);
        in(history_changed, "history_changed", 0.f, 1.f);
        in(history_traced, "history_traced", 0.f, 1.f);
        in(beam_gain, "beam_gain");
        in(torch_search, "torch_search");
        in(torch_edge, "torch_edge");
    }
};
const Tuning::Table<AirLamps> g_air_lamps{"engine_air_light_lamps"};
// A group of the lamps' passes, froxels a side.
constexpr u32 kLampGroup = 4;
} // namespace

// The lamps' light in the air: this frame's volume and the previous one.
struct DaFroxelLamps
{
    u32 w = 0, h = 0, d = 0;
    gvk::Texture3D* tex[2]{};
    gvk::UnorderedAccessView* uav[2]{};
    ref_texture named[2];
    u32 frame = 0; // the frame they last lit the air
    bool failed = false;
};

struct DaFroxels
{
    u32 tier = 0, w = 0, h = 0, d = 0;
    gvk::Texture3D* tex[3]{}; // the air this frame (density, sun visibility), its copy for the next one, the glow
    gvk::UnorderedAccessView* uav[3]{};
    ref_texture named[3];
    ref_shader shader;
    u32 frame = 0; // the frame the injection last ran
    Fmatrix prev_viewproj{}; // the previous injection's view-projection, unjittered
    Fmatrix shadow[3]{}; // view -> cascade texture space, this frame
    u32 shadow_frame[3]{};
    Fvector drift{}; // the medium's drift with the wind, wrapped at the noise's period
    u32 phase = 0;
    u64 failed = 0; // the tier and size the volumes could not be created at (not retried every frame)
    DaFroxelLamps lamps;
    // This frame's: the view space to the previous injection's clip space, the sun's hue at the shafts' strength (none: a
    // zero), the torch's strength (0: none).
    Fmatrix reproject{};
    Fvector glow{};
    float torch = 0.f;
    bool cascades = false; // the last injection read them
};

namespace
{
enum : u32
{
    kCur,
    kHist,
    kInt,
};

DaFroxelFrame g_frame;
u32 g_shown = 0; // the last frame the air showed light, 0: none yet

DaAirSpan froxel_span()
{
    const float nearest = g_air_grid->nearest, farthest = g_air_grid->farthest;
    return {{nearest, farthest - nearest, 1.f / (farthest - nearest), farthest},
        {1.f / Device.mProject.i.x, 1.f / Device.mProject.j.y, 0.f, 0.f}};
}
float g_ground = -flt_max; // the ground's height round the camera, -flt_max: none is known (an underground level)

// The player's own torch, the volume's one local light (DOOM Eternal injects its lights into the froxels). From the
// eye its beam needs no shadow: what an object hides of it lies behind that object from the camera too (in the third
// person its shadows in the air are missing).
struct DaTorch
{
    u32 frame = 0; // the frame it was taken on
    Fvector pos{}, dir{}, colour{};
    float range = 0.f;
    float cos_half = 1.f; // of the cone
    TorchBeam beam = TorchBeam::none;
};
DaTorch g_torch;
// A lamp's in-scatter per unit of its light, by the weather, the torch's and every other's: the air of the volume holds
// the day's haze, which would show a beam even in clear air; a beam stands out in a fog and a rain, and never hides what
// it lights.
struct AirHaze
{
    float fog{}, rain{}, least{}, most{};

    void Read(const Tuning::Section& in)
    {
        in(fog, "fog");
        in(rain, "rain");
        in(least, "least");
        in(most, "most");
    }
};
const Tuning::Table<AirHaze> g_air_haze{"engine_air_haze"};

float air_haze()
{
    const env::WeatherFrame& weather = env::frame().weather;
    const AirHaze& haze = *g_air_haze;
    const float k = ps_r__froxel_torch *
        std::min(haze.fog / std::max(weather.fog_distance, 1.f) + haze.rain * weather.rain_density, haze.most);
    return k >= haze.least ? k : 0.f;
}

void release_lamps(DaFroxelLamps& l)
{
    for (u32 i = 0; i < 2; ++i)
    {
        if (l.named[i])
            l.named[i]->surface_set(nullptr);
        l.named[i] = nullptr;
        _RELEASE(l.uav[i]);
        _RELEASE(l.tex[i]);
    }
    l.frame = 0;
}

void release(DaFroxels& f)
{
    release_lamps(f.lamps);
    f.lamps.failed = false;
    for (u32 i = 0; i < 3; ++i)
    {
        if (f.named[i])
            f.named[i]->surface_set(nullptr);
        f.named[i] = nullptr;
        _RELEASE(f.uav[i]);
        _RELEASE(f.tex[i]);
    }
}

bool allocate(DaFroxels& f, u32 tier)
{
    release(f);
    f.tier = tier;
    const u32 tile = g_air_grid->tile[tier];
    f.w = (Device.dwRenderWidth + tile - 1) / tile;
    f.h = (Device.dwRenderHeight + tile - 1) / tile;
    f.d = g_air_grid->slices[tier];
    const pcstr names[3] = {da_froxel_cur_rt, da_froxel_hist_rt, da_froxel_int_rt};
    for (u32 i = 0; i < 3; ++i)
    {
        gvk::Texture3DDesc desc{};
        desc.Width = f.w;
        desc.Height = f.h;
        desc.Depth = f.d;
        desc.MipLevels = 1;
        desc.Format = i == kInt ? gvk::FORMAT_R16G16B16A16_FLOAT : gvk::FORMAT_R16G16_FLOAT;
        desc.Usage = gvk::USAGE_DEFAULT;
        // The air and its history trade places every frame: both are written.
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
        if (gvk::Failed(HW.pDevice->CreateTexture3D(&desc, nullptr, &f.tex[i])) ||
            gvk::Failed(HW.pDevice->CreateUnorderedAccessView(f.tex[i], nullptr, &f.uav[i])))
        {
            Msg("! [froxels] the %ux%ux%u volumes could not be created: no volumetric sunlight", f.w, f.h, f.d);
            release(f);
            return false;
        }
        f.named[i] = RImplementation.Resources->_CreateTexture(names[i]);
        f.named[i]->surface_set(f.tex[i]);
    }
    f.frame = 0;
    Msg("* [froxels] %ux%ux%u, %.0f m", f.w, f.h, f.d, g_air_grid->farthest);
    return true;
}

// Made when the first lamp lights the air of this size of frame.
bool allocate_lamps(DaFroxels& f)
{
    DaFroxelLamps& l = f.lamps;
    if (l.failed)
        return false;
    const u32 tile = g_air_grid->lamp_tile[f.tier];
    l.w = (Device.dwRenderWidth + tile - 1) / tile;
    l.h = (Device.dwRenderHeight + tile - 1) / tile;
    l.d = f.d;
    const pcstr names[2] = {da_froxel_lamps_rt, da_froxel_lamps_hist_rt};
    for (u32 i = 0; i < 2; ++i)
    {
        gvk::Texture3DDesc desc{};
        desc.Width = l.w;
        desc.Height = l.h;
        desc.Depth = l.d;
        desc.MipLevels = 1;
        desc.Format = gvk::FORMAT_R16G16B16A16_FLOAT;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
        if (gvk::Failed(HW.pDevice->CreateTexture3D(&desc, nullptr, &l.tex[i])) ||
            gvk::Failed(HW.pDevice->CreateUnorderedAccessView(l.tex[i], nullptr, &l.uav[i])))
        {
            Msg("! [froxels] the lamps' %ux%ux%u volumes could not be created: no lamp lights the air", l.w, l.h, l.d);
            release_lamps(l);
            l.failed = true;
            return false;
        }
        l.named[i] = RImplementation.Resources->_CreateTexture(names[i]);
        l.named[i]->surface_set(l.tex[i]);
    }
    return true;
}

// The scene's pass ends here: the volumes are compute work.
void detach_outputs(CBackend& cmd_list)
{
    for (u32 i = 0; i < 4; ++i)
        cmd_list.set_RT(nullptr, i);
    cmd_list.set_ZB(nullptr);
}

void dispatch(CBackend& cmd_list, ShaderElement* element, gvk::UnorderedAccessView* out, u32 gx, u32 gy, u32 gz,
    const auto& constants)
{
    cmd_list.set_Element(element);
    constants();
    auto* ctx = HW.get_context(cmd_list.context_id);
    u32 initial = 1;
    ctx->CSSetUnorderedAccessViews(0, 1, &out, &initial);
    cmd_list.Compute(gx, gy, gz);
    gvk::UnorderedAccessView* none = nullptr;
    ctx->CSSetUnorderedAccessViews(0, 1, &none, &initial);
}

void set_grid(CBackend& cmd_list, const Fvector4& grid)
{
    cmd_list.set_c("da_froxel_grid", grid);
    cmd_list.set_c("da_froxel_range", g_frame.range);
    cmd_list.set_c("da_froxel_ray", g_frame.ray);
}

Fvector4 lamp_grid(const DaFroxelLamps& l) { return {float(l.w), float(l.h), float(l.d), 0.f}; }

// The lamps' volume of the frame, before the first of them: the previous one reprojected into it. `traced`: every other
// froxel is sampled a frame.
bool begin_lamps(CBackend& cmd_list, DaFroxels& f, bool traced)
{
    DaFroxelLamps& l = f.lamps;
    if (l.frame == Device.dwFrame)
        return true;
    if (!l.tex[0] && !allocate_lamps(f))
        return false;
    const bool history = l.frame && l.frame + 1 == Device.dwFrame && !da_history_reset();
    l.frame = Device.dwFrame;
    std::swap(l.tex[0], l.tex[1]);
    std::swap(l.uav[0], l.uav[1]);
    l.named[0]->surface_set(l.tex[0]);
    l.named[1]->surface_set(l.tex[1]);
    cmd_list.Invalidate();
    dispatch(cmd_list, &*f.shader->E[3], l.uav[0], (l.w + kLampGroup - 1) / kLampGroup, (l.h + kLampGroup - 1) / kLampGroup,
        (l.d + kLampGroup - 1) / kLampGroup, [&]
    {
        set_grid(cmd_list, lamp_grid(l));
        cmd_list.set_c("m_froxel_v2w", Device.mInvView);
        cmd_list.set_c("m_froxel_reproj", f.reproject);
        const AirLamps& look = *g_air_lamps;
        cmd_list.set_c("da_froxel_keep", history ? (traced ? look.history_traced : look.history) : 0.f, look.history_changed,
            da_light_grid_frame().changed ? 1.f : 0.f, traced ? 1.f + float(Device.dwFrame & 1) : 0.f);
    });
    return true;
}
} // namespace

namespace
{
void capture_torch()
{
    g_torch.frame = 0;
    if (ps_r__froxel_torch <= 0.f || !g_pGamePersistent)
        return;
    // The lights whose reach takes in the camera's surroundings (the third-person camera stands metres behind the
    // actor); the actor's torch is the one never demoted from its shadow (CTorch::UpdateCL), its widest-reaching spot.
    const ScratchScope scratch;
    ScratchVector<ISpatial*> around(scratch);
    g_pGamePersistent->SpatialSpace.q_sphere(around, STYPE_LIGHTSOURCE, Device.vCameraPosition, g_air_lamps->torch_search);
    const light* best = nullptr;
    for (ISpatial* s : around)
    {
        const light* L = (const light*)s->dcast_Light();
        if (L && L->flags.bActive && L->flags.bNeverDemote && L->flags.type == IRender_Light::SPOT &&
            (!best || L->range > best->range))
            best = L;
    }
    if (!best || best->range <= EPS_L)
        return;
    g_torch.frame = Device.dwFrame;
    g_torch.pos = best->position;
    g_torch.dir = best->direction;
    g_torch.colour.set(best->color.r, best->color.g, best->color.b);
    g_torch.range = best->range;
    g_torch.cos_half = _cos(best->cone * 0.5f);
    g_torch.beam = best->torch_beam();
}
} // namespace

const DaFroxelFrame& da_froxel_frame() { return g_frame; }

// It is asked before the frame knows its lights: the frame before answers.
std::optional<DaAirSpan> da_air_span()
{
    if (!g_shown || g_shown + 1 < Device.dwFrame)
        return {};
    return froxel_span();
}

void da_froxel_capture()
{
    g_ground = da_snow_ground_mean(Device.vCameraPosition.x, Device.vCameraPosition.z, g_air_medium->ground_radius);
    capture_torch();
}

bool da_air_lamps_on()
{
    return RImplementation.o.advancedpp && ps_r2_ls_flags.is(R2FLAG_VOLUMETRIC_LIGHTS) && ps_r_lighting_quality > 1;
}

DaAirLamp da_air_lamp(const light& L, bool shadowed)
{
    DaAirLamp air;
    if (!da_air_lamps_on())
        return air;
    // The sphere about the lamp the beam's slices were spread over: a cone's own, a cube face's.
    const float radius = std::max(L.flags.type == IRender_Light::SPOT ? L.spatial.sphere.R : L.range * 0.7071f, 0.05f);
    // (The player's torch is the volume's own light, r4_rendertarget_phase_froxels.cpp DaTorch.)
    const float haze = shadowed && !L.flags.bNeverDemote ? air_haze() * g_air_medium->extinction() : 0.f;
    const float beam = L.flags.bVolumetric ? g_air_lamps->beam_gain * L.m_volumetric_intensity / radius : 0.f;
    const float reach = L.range * g_lamp_light->reach * (L.flags.bVolumetric ? L.m_volumetric_distance : 1.f);
    if (reach <= 0.05f || haze + beam <= 0.f)
        return air;
    air.gain = haze + beam;
    air.inv_reach2 = 1.f / (reach * reach);
    return air;
}

DaAirLamp da_air_glow(const float range, const float volumetric)
{
    if (volumetric <= 0.f || !da_air_lamps_on())
        return {};
    const float reach = range * g_lamp_light->reach;
    return {g_air_lamps->beam_gain * volumetric / (range * 0.7071f), 1.f / (reach * reach)};
}

void CRenderTarget::froxels_create()
{
    froxels_destroy();
    m_froxels = xr_new<DaFroxels>();
    CBlender_da_froxel blender;
    m_froxels->shader.create(&blender, "r2" DELIMITER "da_froxel");
}

void CRenderTarget::froxels_destroy()
{
    if (!m_froxels)
        return;
    release(*m_froxels);
    xr_delete(m_froxels);
}

void CRenderTarget::froxels_note_cascade(u32 cascade, const Fmatrix& m_shadow)
{
    if (m_froxels && cascade < 3)
    {
        m_froxels->shadow[cascade] = m_shadow;
        m_froxels->shadow_frame[cascade] = Device.dwFrame;
    }
}

bool CRenderTarget::froxels_ran() const { return g_frame.frame == Device.dwFrame; }

bool CRenderTarget::phase_froxel_air(CBackend& cmd_list, bool lamps)
{
    if (!m_froxels || !m_froxels->shader || !RImplementation.o.advancedpp || !(ps_r_sun_shafts || lamps))
        return false;
    DaFroxels& f = *m_froxels;

    // The cascades the sun accumulated this frame, from the near one up without a gap: none in a frame without the sun's
    // pass (a moonless night), where only the torch lights the air, and none left once the lamps draw their maps.
    u32 cascades = 0;
    while (!lamps && cascades < 3 && f.shadow_frame[cascades] == Device.dwFrame)
        ++cascades;

    // The glow wants the weather's shaft strength and the sun's cascades; the lit particles, while some are about, want
    // the sun's visibility while there is a sun.
    const env::WeatherFrame& weather = env::frame().weather;
    const float strength = (weather.sun_shafts + ps_r2_sun_shafts_value) * cloud_sun_visibility *
        g_air_medium->level * ps_r__froxel_strength;
    const bool glow = cascades && strength > 0.0001f;
    light* sun = (light*)RImplementation.Lights.sun._get();
    Fvector colour{sun->color.r, sun->color.g, sun->color.b};
    const float length = colour.magnitude();
    // The player's torch, taken before the cascades were recorded (da_froxel_capture), at the weather's strength.
    const float torch_k = ps_r_sun_shafts && g_torch.frame == Device.dwFrame ? air_haze() : 0.f;
    const bool torch = torch_k > 0.f;
    if (!glow && !torch && !lamps && !(da_particle_light_wanted() && length > 0.01f))
        return false;

    const u32 tier = std::clamp<u32>(ps_r_sun_shafts, 1, u32(g_air_grid->tile.size())) - 1;
    const u32 tile = g_air_grid->tile[tier];
    const u64 key = (u64(tier + 1) << 40) | (u64(Device.dwRenderWidth) << 20) | u64(Device.dwRenderHeight);
    if (!f.tex[0] || f.tier != tier || f.w != (Device.dwRenderWidth + tile - 1) / tile ||
        f.h != (Device.dwRenderHeight + tile - 1) / tile)
    {
        if (f.failed == key)
            return false;
        if (!allocate(f, tier))
        {
            f.failed = key;
            return false;
        }
        f.failed = 0;
    }

    if (!cascades && !torch && !lamps)
        return false;
    GPU_MARK_CTX(cmd_list, phase_froxel_air);

    // The sun's hue at the stock shafts' brightness (they lit the air with a unit-length colour).
    colour = length > EPS_S ? colour.div(length) : Fvector{0.577f, 0.577f, 0.577f};
    f.glow = colour.mul(glow ? strength : 0.f);
    f.torch = torch_k;

    // The medium drifts with the wind; the noise's lattice repeats every 256 cells, and so does the drift.
    const float dt = std::min(Device.fTimeDelta, 0.1f);
    const AirMedium& medium = *g_air_medium;
    const float period = 256.f / medium.noise_frequency();
    const env::WindFrame& air = env::frame().wind;
    f.drift.x = fmodf(f.drift.x - _sin(air.dir) * air.SpeedMs() * medium.drift * dt, period);
    f.drift.z = fmodf(f.drift.z - _cos(air.dir) * air.SpeedMs() * medium.drift * dt, period);

    // (Air whose sun was not read is no history of its shadows.)
    const bool history = f.frame && f.frame + 1 == Device.dwFrame && !da_history_reset() && (f.cascades || !cascades);
    f.reproject.mul(f.prev_viewproj, Device.mInvView);
    // A 16-phase depth jitter, bit-reversed so consecutive frames sample far apart in the slice (DOOM).
    f.phase = (f.phase + 1) & 15;
    const u32 bits = ((f.phase & 1) << 3) | ((f.phase & 2) << 1) | ((f.phase & 4) >> 1) | ((f.phase & 8) >> 3);
    const float jitter = (float(bits) + 0.5f) / 16.f;

    g_frame.frame = Device.dwFrame;
    g_frame.grid.set(float(f.w), float(f.h), float(f.d), 0.f);
    const DaAirSpan span = froxel_span();
    g_frame.range = span.range;
    g_frame.ray = span.ray;

    detach_outputs(cmd_list);
    if (cascades)
        rt_smap_depth->set_slice_read(-1);
    f.named[kCur]->surface_set(f.tex[kCur]);
    f.named[kHist]->surface_set(f.tex[kHist]);
    // (The two names took each other's volume: a stage that still holds either name is bound again.)
    cmd_list.Invalidate();

    dispatch(cmd_list, &*f.shader->E[0], f.uav[kCur], (f.w + 7) / 8, (f.h + 7) / 8, f.d, [&]
    {
        set_grid(cmd_list, g_frame.grid);
        cmd_list.set_c("m_froxel_v2w", Device.mInvView);
        cmd_list.set_c("m_froxel_reproj", f.reproject);
        cmd_list.set_c("m_froxel_shadow0", f.shadow[0]);
        cmd_list.set_c("m_froxel_shadow1", f.shadow[1]);
        cmd_list.set_c("m_froxel_shadow2", f.shadow[2]);
        // Where nothing may light the air only the sun's visibility is read: the wisps' noise is skipped. Without a
        // ground (rooms) the air is as dense at every height.
        const bool ground = g_ground > -flt_max;
        const bool wisps = glow || torch || da_air_lamps_on();
        cmd_list.set_c("da_froxel_media", medium.extinction(), ground ? 1.f / medium.thinning : 0.f, wisps ? medium.wisp_share : 0.f,
            ground ? g_ground + medium.eyes : 0.f);
        cmd_list.set_c("da_froxel_wind", f.drift.x, 0.f, f.drift.z, medium.noise_frequency());
        cmd_list.set_c("da_froxel_frame", jitter, float(cascades), history ? medium.history : 0.f,
            fmodf(air.time, medium.stir_walk) / medium.stir_walk);
        cmd_list.set_c("da_froxel_stir", medium.stir_walk, 1.f / medium.stir_breaks, 0.f, 0.f);
    });
    if (cascades)
        rt_smap_depth->set_slice_read(SE_SUN_FAR);
    // The next frame's history: the injection cannot read the volume it writes, so the next one writes the other volume
    // and reads this one. The names follow at the next injection: the integration and the lit particles of this frame
    // read this frame's air.
    std::swap(f.tex[kCur], f.tex[kHist]);
    std::swap(f.uav[kCur], f.uav[kHist]);
    f.frame = Device.dwFrame;
    f.prev_viewproj = Device.mFullTransform;
    f.cascades = cascades != 0;
    return true;
}

void CRenderTarget::phase_froxel_lamps(CBackend& cmd_list, const DaLvAir& air)
{
    if (!air.count || !m_froxels || air.z0 >= g_air_grid->farthest)
        return;
    if (!froxels_ran() && !phase_froxel_air(cmd_list, true))
        return;
    DaFroxels& f = *m_froxels;
    DaFroxelLamps& l = f.lamps;
    GPU_MARK_CTX(cmd_list, phase_froxel_lamps);
    detach_outputs(cmd_list);
    if (!begin_lamps(cmd_list, f, false))
        return;

    // The box of the volume the batch's lamps reach, from a group's corner.
    const auto cells = [](float a, float b, u32 size, u32& first, u32& groups) {
        const u32 lo = u32(clampr(std::min(a, b), 0.f, 1.f) * float(size)) & ~(kLampGroup - 1);
        const u32 hi = u32(std::ceil(clampr(std::max(a, b), 0.f, 1.f) * float(size)));
        first = lo;
        groups = hi > lo ? (hi - lo + kLampGroup - 1) / kLampGroup : 0;
    };
    const float nearest = g_air_grid->nearest, farthest = g_air_grid->farthest;
    const auto depth = [nearest, farthest](float z) { return _sqrt(clampr((z - nearest) / (farthest - nearest), 0.f, 1.f)); };
    const float px = .5f * Device.mProject.i.x, py = .5f * Device.mProject.j.y;
    u32 first[3], groups[3];
    cells(.5f + px * air.x0, .5f + px * air.x1, l.w, first[0], groups[0]);
    cells(.5f - py * air.y0, .5f - py * air.y1, l.h, first[1], groups[1]);
    cells(depth(air.z0), depth(air.z1), l.d, first[2], groups[2]);
    if (!groups[0] || !groups[1] || !groups[2])
        return;

    // Each batch adds to what the ones before it wrote: the layer orders the volume's writers.
    da_lv_bind_compute(cmd_list);
    dispatch(cmd_list, &*f.shader->E[4], l.uav[0], groups[0], groups[1], groups[2], [&]
    {
        set_grid(cmd_list, lamp_grid(l));
        da_lv_set_axes(cmd_list);
        cmd_list.set_c("da_froxel_batch", float(air.first), float(air.count), float(Device.dwFrame & 0xFFFF), 0.f);
        cmd_list.set_c("da_froxel_box", float(first[0]), float(first[1]), float(first[2]), 0.f);
    });
}

void CRenderTarget::phase_froxel_apply(CBackend& cmd_list)
{
    if (!m_froxels || !m_froxels->shader)
        return;
    DaFroxels& f = *m_froxels;
    DaFroxelLamps& l = f.lamps;
    if (da_light_grid_frame().air && da_rt_air_lamps_live() && (froxels_ran() || phase_froxel_air(cmd_list, true)))
    {
        GPU_MARK_CTX(cmd_list, phase_froxel_lamps);
        detach_outputs(cmd_list);
        if (begin_lamps(cmd_list, f, true))
            da_rt_air_lamps_pass(lamp_grid(l), g_frame.range, g_frame.ray, l.uav[0]);
    }
    const bool lamps = l.frame == Device.dwFrame;
    if (!froxels_ran() || (f.glow.square_magnitude() <= 0.f && f.torch <= 0.f && !lamps))
        return;
    g_shown = Device.dwFrame;
    GPU_MARK_CTX(cmd_list, phase_froxel_apply);
    detach_outputs(cmd_list);
    dispatch(cmd_list, &*f.shader->E[1], f.uav[kInt], (f.w + 7) / 8, (f.h + 7) / 8, 1, [&]
    {
        set_grid(cmd_list, g_frame.grid);
        cmd_list.set_c("m_froxel_v2w", Device.mInvView);
        cmd_list.set_c("da_froxel_sun", f.glow.x, f.glow.y, f.glow.z, 0.f);
        cmd_list.set_c("da_froxel_air_lamps", lamps ? 1.f : 0.f, 1.f / g_air_medium->extinction(), 0.f, 0.f);
        // The torch in view space: position and 1 / range^2 (0: none), direction and the cone's cosine, its light at
        // the beam's strength and the cosine where the cone's edge has faded in, or the shape of a torch's own beam.
        Fvector pos{}, dir{};
        Device.mView.transform_tiny(pos, g_torch.pos);
        Device.mView.transform_dir(dir, g_torch.dir);
        dir.normalize_safe();
        const float k = f.torch;
        const float shape = g_torch.beam != TorchBeam::none ? 1.f + float(g_torch.beam) :
            g_torch.cos_half + (1.f - g_torch.cos_half) * g_air_lamps->torch_edge;
        cmd_list.set_c("da_froxel_torch_pos", pos.x, pos.y, pos.z, k > 0.f ? 1.f / (g_torch.range * g_torch.range) : 0.f);
        cmd_list.set_c("da_froxel_torch_dir", dir.x, dir.y, dir.z, g_torch.cos_half);
        cmd_list.set_c("da_froxel_torch_col", g_torch.colour.x * k, g_torch.colour.y * k, g_torch.colour.z * k,
            shape);
    });

    // Every pixel's share, into the volumetric light target.
    da_vrs_scope vrs(cmd_list, VrsPass::Volumetric);
    phase_vol_accumulator(cmd_list);
    cmd_list.SetViewport({0.f, 0.f, float(Device.dwRenderWidth), float(Device.dwRenderHeight), 0.f, 1.f});
    cmd_list.set_Element(f.shader->E[2]);
    set_grid(cmd_list, g_frame.grid);
    u32 offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);
    cmd_list.set_Geometry(g_combine);
    cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}
} // namespace xray::render
