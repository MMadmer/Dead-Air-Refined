#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
// Base targets
#define     r2_RT_base          "$user$base_"
#define     r2_RT_base_depth    "$user$base_depth"
#define     r2_RT_output        "$user$output_"     // an HDR output: the swap chain's buffer
#define     r2_RT_output_sdr    "$user$output_sdr"  // an HDR output: the picture as the captures keep it
#define     r2_RT_sight         "$user$sight"       // the finished picture before the colours are told apart for a player
#define     r2_RT_marks         "$user$marks"       // who a pixel of the G-buffer is (SceneMark), R8, render size
#define     r2_RT_save_picture  "$user$da_save_picture"

// r3xx code-path (MRT)
#define     r2_RT_depth         "$user$depth"       // MRT
#define     r2_RT_render_depth  "$user$render_depth" // the scene's depth while an upscaler runs
#define     r2_RT_P             "$user$position"    // MRT
#define     r2_RT_albedo        "$user$albedo"      // MRT

// other
#define     r2_RT_SSR           "$user$ssr"         // --- the scene as combine_1 left it
#define     r2_RT_accum         "$user$accum"       // --- 16 bit fp or 16 bit fx

#define     r2_T_envs0          "$user$env_s0"
#define     r2_T_envs1          "$user$env_s1"

#define     r2_T_sky0           "$user$sky0"
#define     r2_T_sky1           "$user$sky1"

// 3D PDA: the whole PDA dialog rasterized once per frame; the pda screen material samples it.
#define     r2_RT_ui            "$user$ui"
#define     r2_RT_SSR_display   "$user$ssr_display" // --- the same in display colours, for shaders that state no light
#define     r2_RT_generic0      "$user$generic0"

#define     r2_RT_generic1      "$user$generic1"

#define     r2_RT_generic2      "$user$generic2"    // --- // Igor: for volumetric lights
#define     r2_RT_generic       "$user$generic"     // --- actually generic3

#define     r2_RT_SunShaftsMask "$user$SunShaftsMask"
#define     r2_RT_SunShaftsMaskSmoothed "$user$SunShaftsMaskSmoothed"
#define     r2_RT_SunShaftsPass0 "$user$SunShaftsPass0"
#define     r2_RT_smaa_edges    "$user$smaa_edges"   // --- SMAA pass 1 output (RG edge mask)
#define     r2_RT_smaa_blend    "$user$smaa_blend"   // --- SMAA pass 2 output (blend weights)
#define     r2_RT_gtao          "$user$gtao_0"      // GTAO: view-z + raw AO for the guided filter
#define     r2_RT_gtao_cur      "$user$gtao_cur"    // GTAO: the filtered AO before the temporal pass
#define     r2_RT_gtao_hist0    "$user$gtao_hist0"  // GTAO: the temporal history (AO, view-z), ping
#define     r2_RT_gtao_hist1    "$user$gtao_hist1"  // and pong
#define     r2_RT_taa_history   "$user$taa_history"  // camera-TAA history (previous resolved frame, 10-bit)
#define     r2_RT_taa_resolve   "$user$taa_resolve"  // camera-TAA resolve MRT1: this frame's history before the copy
#define     r2_RT_reactive      "$user$reactive"     // upscaler reactive mask, R8, render size
#define     r2_RT_upscaled      "$user$upscaled"     // upscaler output, RGBA16F + UAV, display size
#define     r2_RT_upscaled_display "$user$upscaled_display" // the same in display colours, for a last pass that states no light
#define     r2_RT_post_display  "$user$post_display" // combine_2 and the flares at display size, read by phase_pp
#define     r2_RT_velocity      "$user$velocity"     // motion vectors, RG16F, render size: G-buffer MRT 2
#define     r2_RT_da_mblur_vz   "$user$da_mblur_vz"   // motion blur: half motion and depth per render pixel, RGBA16F
#define     r2_RT_da_mblur_tile "$user$da_mblur_tile" // motion blur: the longest motion of each tile, RG16F
#define     r2_RT_da_mblur_near "$user$da_mblur_near" // motion blur: of each tile and its neighbours, RG16F

#define     r2_RT_ssao_temp     "$user$ssao_temp"   // the ambient occlusion combine_1 reads

#define     r2_RT_bloom1        "$user$bloom1"
#define     r2_RT_bloom2        "$user$bloom2"

#define     r2_RT_luminance_src "$user$tonemap_src" // --- prev-frame-result
#define     r2_RT_luminance_cur "$user$tonemap"     // --- result
#define     r2_RT_luminance_pool "$user$luminance"  // --- pool

#define     r2_RT_smap_depth    "$user$smap_depth"  // --- directional
#define     r2_RT_smap_cache    "$user$smap_cache"  // the lamps' static casters, a page each: with its number (da_smap_cache.cpp)
#define     r2_RT_smap_rain     "$user$smap_rain"
#define     r2_RT_smap_rain_static "$user$smap_rain_static" // what stands still of it (r3_R_rain.cpp)
#define     r2_RT_smap_rain_cover "$user$smap_rain_cover" // with what moves over it, without the plants
#define     r2_RT_smap_flash    "$user$smap_flash"  // a lightning discharge's (da_flash.cpp)
#define     r2_RT_smap_hud      "$user$smap_hud"    // --- first-person self-shadow

// Depth slice rmNear() squeezes the first-person HUD into, so it can never intersect the
// world. It doubles as the marker of a HUD pixel: nothing else in the frame reaches it,
// because at a 0.05 m near plane this depth is a distance of about 5 cm from the eye.
static constexpr float r2_hud_depth_limit = 0.02f;

#define     r2_async_ss         "$user$async_ss"

#define     r2_material         "$user$material"
#define     r2_ds2_fade         "$user$ds2_fade"

#define     r2_jitter           "$user$jitter_"     // --- dither
#define     r2_jitter_mipped    "$user$jitter_mipped" // --- dither
#define     r2_smaa_area        "$user$smaa_area"    // --- lookup table, 160x560 R8G8
#define     r2_smaa_search      "$user$smaa_search"  // --- lookup table, 64x16 R8
#define     r2_blue_noise       "$user$blue_noise"  // --- 128x128 R8G8 blue-noise tile (GTAO jitter)
#define     r2_sunmask          "sunmask"
// The cloud deck field rendered once per frame (phase_cloud_map); the sun passes read it
// through s_lmap, the visible deck through s_cloud_map.
// The baked, level-wide water map (R = surface world Y, G = coverage, B = bed world Y,
// A = metres to the nearest bank) and the ripple simulation's ping-pong pair (R = height now,
// G = height one step back), a window of env::WaterFrame::ripple_window.z metres around the
// camera. Mapped by da_water_map / da_water_map2 and da_water_rip.
// Only the ripple is a render target. The field is a CPU bake uploaded once per level as
// a plain immutable texture (r4_water_field.cpp), so it lives under the same $user$ namespace
// but never appears in the render target list.
// "$user$water_ripple0" is the finished step every reader binds; the solver's last scratch buffer and it exchange
// their images.
#define r2_RT_water_field "$user$water_field"
#define r2_RT_water_ripple "$user$water_ripple"
#define r2_RT_water_ripple_fft "$user$water_ripple_fft"

// The water standing on the actor's visor: one RGBA16F map of the glass in front of the eye,
// at the screen's own aspect so a drop is round, stepped by phase_visor_drops. R = the water's
// thickness in millimetres, G = the film left behind by a trail or a wipe, BA = the velocity of
// the water at this texel in millimetres per second. "0" is the finished step every reader
// binds; a step is drawn into the scratch and the two then exchange their images.
#define r2_RT_visor_drops "$user$visor_drops"
// The puddle fill map: how deep rain would stand at this texel, R16F, 0..1 of
// env::WaterMap::fill_depth. Baked in the same sweep as the field above and uploaded
// beside it (r4_water_field.cpp), so it is no more a render target than the field is. Mapped by
// da_water_map, read by da_puddles.h in both halves of a puddle.
#define r2_RT_puddle_fill "$user$puddle_fill"
#define r2_RT_cloud_map "$user$cloud_map"
#define r2_RT_depth_copy "$user$depth_copy"
#define r2_RT_clouds0 "$user$clouds0"
#define r2_RT_clouds1 "$user$clouds1"

// The feature lanes' targets.
// Variable rate shading.
// The luminance contrast of the finished frame (1/8 size) and the previous frame's rate image.
#define r2_RT_vrs_contrast "$user$vrs_contrast"
#define r2_RT_vrs_prev "$user$vrs_prev"
// Ray tracing.
// Ray traced sun shadow: the raw trace, its history pair and the filtered mask the sun passes read.
#define r2_RT_rt_sun_raw "$user$rt_sun_raw"
#define r2_RT_rt_sun_hist0 "$user$rt_sun_hist0"
#define r2_RT_rt_sun_hist1 "$user$rt_sun_hist1"
#define r2_RT_rt_sun "$user$rt_sun"
// Ray traced AO at half size and its history pair.
#define r2_RT_rt_ao_half "$user$rt_ao_half"
#define r2_RT_rt_ao_hist0 "$user$rt_ao_hist0"
#define r2_RT_rt_ao_hist1 "$user$rt_ao_hist1"
// Ray traced reflections: the requests the water and puddle passes write, and the traced result.
#define r2_RT_rt_refl_req "$user$rt_refl_req"
#define r2_RT_rt_refl "$user$rt_refl"
#define r2_RT_rt_refl_display "$user$rt_refl_display" // the same in display colours, for shaders that state no light
// Ray traced reflections of glossy surfaces: the half-resolution trace (colour, hit distance), the history pair,
// the full-resolution result combine_1 reads and the previous frame's linear colour the trace reuses.
#define r2_RT_rt_gloss_raw "$user$rt_gloss_raw"
#define r2_RT_rt_gloss_dist "$user$rt_gloss_dist"
#define r2_RT_rt_gloss_hist0 "$user$rt_gloss_hist0"
#define r2_RT_rt_gloss_hist1 "$user$rt_gloss_hist1"
#define r2_RT_rt_gloss "$user$rt_gloss"
#define r2_RT_rt_gloss_scene "$user$rt_gloss_scene"
// Ray traced global illumination (raytracing.md 3.11): the trace, its depth, the history pairs, the filter's spare, the result.
#define r2_RT_rt_gi_raw "$user$rt_gi_raw"
#define r2_RT_rt_gi_z "$user$rt_gi_z"
#define r2_RT_rt_gi_hist0 "$user$rt_gi_hist0"
#define r2_RT_rt_gi_hist1 "$user$rt_gi_hist1"
#define r2_RT_rt_gi_aux0 "$user$rt_gi_aux0"
#define r2_RT_rt_gi_aux1 "$user$rt_gi_aux1"
#define r2_RT_rt_gi_tmp "$user$rt_gi_tmp"
#define r2_RT_rt_gi "$user$rt_gi"
// The filters' guide (rt/rt_guide.hlsl): linear view z, view normal, foliage.
#define r2_RT_rt_guide "$user$rt_guide"
// The lamps' traced visibility (raytracing.md 3.12), four lamps a slice of one array.
#define r2_RT_rt_lamps "$user$rt_lamps"

#define     r2_base             "$user$base"

static constexpr auto c_ssky0 = "s_sky0";
static constexpr auto c_ssky1 = "s_sky1";
static constexpr auto c_sclouds0 = "s_clouds0";
static constexpr auto c_sclouds1 = "s_clouds1";

#define JITTER(a) r2_jitter #a

// configs\engine\lamp_shadows.ltx: the square of a lamp, in texels of its side, and where its shadows begin.
struct LampShadowMap
{
    float near_plane;
    u32 least, usual, most;

    void Read(const Tuning::Section& in)
    {
        in(near_plane, "near", EPS_L);
        in(least, "least", 16, 2048);
        in(usual, "usual", 1, 2048);
        in(most, "most", least, 2048);
    }
};
inline const Tuning::Table<LampShadowMap> g_lamp_shadow_map{"engine_lamp_shadow_map"};

const u32 TEX_material_LdotN = 128; // diffuse, X, almost linear = small res
const u32 TEX_material_LdotH = 256; // specular, Y
const u32 TEX_material_Count = 4; // Number of materials, Z
const u32 TEX_jitter = 64;
const u32 TEX_jitter_count = 4;

// deffer
#define SE_R2_NORMAL_HQ     0 // high quality/detail
#define SE_R2_NORMAL_LQ     1 // low quality
#define SE_R2_SHADOW        2 // shadow generation

// spot
#define SE_L_FILL           0
#define SE_L_UNSHADOWED     1
#define SE_L_NORMAL         2 // typical, scaled
#define SE_L_FULLSIZE       3 // full texture coverage
#define SE_L_TRANSLUENT     4 // with opacity/color mask

// sun
#define SE_SUN_NEAR         0
#define SE_SUN_MIDDLE       1
#define SE_SUN_FAR          2

// configs\engine\surface_light.ltx.
struct SurfaceLight
{
    float thing_hemi, thing_sun, gloss_curve;

    void Read(const Tuning::Section& in)
    {
        in(thing_hemi, "thing_hemi");
        in(thing_sun, "thing_sun");
        in(gloss_curve, "gloss_curve", 0.f);
    }
};
inline const Tuning::Table<SurfaceLight> g_surface_light{"engine_surface_light"};

extern float ps_r2_gloss_factor;
IC float u_diffuse2s(float x, float y, float z)
{
    float v = (x + y + z) / 3.f;
    return ps_r2_gloss_factor * ((v < 1) ? powf(v, g_surface_light->gloss_curve) : v);
}

IC float u_diffuse2s(Fvector3& c)
{
    return u_diffuse2s(c.x, c.y, c.z);
}
} // namespace xray::render
