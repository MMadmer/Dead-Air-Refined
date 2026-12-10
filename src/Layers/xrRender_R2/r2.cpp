#include "stdafx.h"

#include "xrCore/PostProcess/PPInfo.hpp"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"
#include "xrEngine/da_season.h"
#include "xrEngine/da_snow_field.h"

#include "Layers/xrRender/FBasicVisual.h"
#include "Layers/xrRender/SkeletonCustom.h"
#include "Layers/xrRender/dxWallMarkArray.h"
#include "Layers/xrRender/dxUIShader.h"
#if defined(USE_DX11)
#include "Layers/xrRenderDX11/dx11GpuTimers.h"
#include "Layers/xrRender/da_clusters.h"
#include "Layers/xrRender/da_autolod.h"
#endif

#if defined(USE_DX11)
#include "Layers/xrRenderDX11/3DFluid/dx113DFluidManager.h"
#endif
#if RENDER == R_R4
#include "Layers/xrRender/da_snow.h"
#include "Layers/xrRender/da_grass_blades.h"
#include "Layers/xrRender/da_hzb.h"
#include "Layers/xrRender/da_veg.h"
#include "Layers/xrRender/da_trees_bake.h"
#include "Layers/xrRender/da_menu_frame.h"
#include "Layers/xrRender/da_ui_picture.h"
#include "Layers/xrRenderPC_R4/da_upscaler.h"
#include "Layers/xrRenderPC_R4/da_framegen.h"
#include "Layers/xrRenderPC_R4/da_rt.h"
#include "Layers/xrRenderPC_R4/da_particle_light.h"
#include "Layers/xrRenderPC_R4/da_light_volumes.h"
#endif

// Declared BEFORE the render namespace opens: a block-scope extern inside it binds to the
// enclosing namespace and dies at link. These live in the engine (xr_ioc_cmd.cpp).
extern ENGINE_API float ps_gamma, ps_brightness, ps_contrast;
extern ENGINE_API int ps_r__puddle_fill;
extern ENGINE_API int ps_r__rain_quality;

namespace xray::render::RENDER_NAMESPACE
{
bool CRender::sun_cascades_this_frame() const
{
    if (!ps_r2_ls_flags.test(R2FLAG_SUN) || o.sunstatic || !g_pGamePersistent)
        return false;
    // The sun light's colour as CLight_DB::Update sets it.
    const Fvector3& c = g_pGamePersistent->Environment().CurrentEnv.sun_color;
    return u_diffuse2s(c.x * ps_r2_sun_lumscale, c.y * ps_r2_sun_lumscale, c.z * ps_r2_sun_lumscale) > EPS;
}

#if defined(USE_DX11)
void flush_gamesave_screenshots();
#endif

CRender RImplementation;

//////////////////////////////////////////////////////////////////////////
class CGlow : public IRender_Glow
{
public:
    bool bActive;

public:
    CGlow() : bActive(false) {}
    virtual void set_active(bool b) { bActive = b; }
    virtual bool get_active() { return bActive; }
    virtual void set_position(const Fvector& P) {}
    virtual void set_direction(const Fvector& D) {}
    virtual void set_radius(float R) {}
    virtual void set_texture(LPCSTR name) {}
    virtual void set_color(const Fcolor& C) {}
    virtual void set_color(float r, float g, float b) {}
};

float r_dtex_range = 50.f;
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_dynamic(dxRender_Visual* pVisual, float cdist_sq, u32 phase)
{
    int id = SE_R2_SHADOW;
    if (CRender::PHASE_NORMAL == phase)
    {
        id = ((_sqrt(cdist_sq) - pVisual->vis.sphere.R) < r_dtex_range) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    }
    return pVisual->shader->E[id]._get();
}
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_static(dxRender_Visual* pVisual, float cdist_sq, u32 phase)
{
    if (!pVisual->shader)
        return nullptr;
    int id = SE_R2_SHADOW;
    if (CRender::PHASE_NORMAL == phase)
    {
        id = ((_sqrt(cdist_sq) - pVisual->vis.sphere.R) < r_dtex_range) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    }
    return pVisual->shader->E[id]._get();
}
static class cl_parallax : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        float h = ps_r2_df_parallax_h;
        cmd_list.set_c(C, h, -h / 2.f, 1.f / r_dtex_range, 1.f / r_dtex_range);
    }
} binder_parallax;

#if defined(USE_DX11)
static class cl_LOD : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.LOD.set_LOD(C); }
} binder_LOD;

static class cl_da_fade : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.LOD.set_fade(C); }
} binder_da_fade;
#endif

// The G-buffer's addressing: the render size, and the reconstruction of the view ray with the
// projection jitter folded in (da_temporal.h) - after the upscale too, where the G-buffer is read
// by uv (tc * pos_decompression_params2.xy).
static class cl_pos_decompress_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
#if defined(USE_DX11)
        cmd_list.set_c(C, da_pos_decompress(Device.fFOV));
#elif defined(USE_OGL)
        const float VertTan = tanf(deg2rad(Device.fFOV / 2.0f));
        const float HorzTan = VertTan / Device.fASPECT;
        cmd_list.set_c(
            C, HorzTan, VertTan, (2.0f * HorzTan) / (float)Device.dwWidth, (2.0f * VertTan) / (float)Device.dwHeight);
#else
#   error No graphics API selected or enabled!
#endif
    }
} binder_pos_decompress_params;

static class cl_pos_decompress_params2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, (float)Device.dwRenderWidth, (float)Device.dwRenderHeight, 1.0f / (float)Device.dwRenderWidth,
            1.0f / (float)Device.dwRenderHeight);
    }
} binder_pos_decompress_params2;

static class cl_water_intensity : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& env = g_pGamePersistent->Environment().CurrentEnv;
        const float fValue = env.m_fWaterIntensity;
        cmd_list.set_c(C, fValue, fValue, fValue, 0.f);
    }
} binder_water_intensity;

static class cl_sun_shafts_intensity : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& env = g_pGamePersistent->Environment().CurrentEnv;
        // Rays come from the sun that reaches the ground: the cloud cover that dims the world
        // dims them too, so a sun behind a thick deck no longer shafts into the eyes.
        const float fValue = (env.m_fSunShaftsIntensity + ps_r2_sun_shafts_value) *
            g_pGamePersistent->Environment().cloud_sun_visibility;
        cmd_list.set_c(C, fValue, fValue, fValue, 0.f);
    }
} binder_sun_shafts_intensity;

// Screen-space contact shadows: x = strength (0 = off), y = ray length, z = thickness, w = steps.
// Consumed by da_sss.h from the near sun pass.
static class cl_da_sss : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__sss, ps_r__sss_len, ps_r__sss_thick, ps_r__sss_steps);
    }
} binder_da_sss;

// Standing water for this frame. The puddle reflection pass reads it to skip itself entirely
// while there are no puddles - the fullscreen pass otherwise pays a G-buffer load plus the mask
// math per pixel just to output zeros. Deliberately the PUDDLE clock and not the film's: the
// overlay only ever paints inside the puddle mask, so damp ground is no reason to run it.
float g_da_rain_wetness = 0.f;

// Where the water is, split three ways (da_wetness in the shaders). One accumulator for all of
// it is why the world went from bone dry to soaked and back on a single ninety-second ramp,
// with the puddles, the darkening and the sheen all rising and falling in lockstep.
//
//   film    - the sheet lying on top. Appears in seconds, gone about a minute after the rain.
//   porous  - what the material took up. Slow both ways; the old accumulator's own constants.
//   puddle  - standing water. Fills at the RAIN RATE (a drizzle barely puddles at all, which
//             is the point of separating it) and drains over about ten minutes.
//
// Every constant is a ratio of the two shipped knobs, so r__puddles_buildup 90 with
// r__puddles_dry 4 lands exactly on 5 s / 60 s, 90 s / 6 min and 180 s / 10 min, and moving
// either knob still moves all three together the way a player would expect.
//
// rain_params keeps its old shape for the shaders that already read it - x = raw rain right
// now, y = the accumulator, z = puddle share, w = debug mode - and y is now specifically the
// standing water, which is the only one of the three the puddle mask ever meant.
struct da_wet_state
{
    float film{};
    float porous{};
    float puddle{};
    float rain{};             // raw rain density this frame
    Fvector4 rain_params{};   // the legacy constant, assembled once and handed out
    u32 marker{};
};
static da_wet_state g_da_wet;

// A level load (a save, a level change) starts the ground over: the accumulator otherwise
// carried a storm's puddles into a save made in clear weather. Resolved on the first frame the
// binder runs after the load, when the restored weather is current - raining: the ground has
// been under it for a while (1); dry: dry (0).
static bool g_da_rain_wetness_reset = false;
void da_rain_wetness_on_level_load() { g_da_rain_wetness_reset = true; }

// The three clocks, in seconds, expressed as ratios of the two shipped knobs so that neither
// stops meaning what its name says.
static constexpr float da_wet_film_rise = 1.f / 18.f;   //   5 s at buildup 90
static constexpr float da_wet_film_fall = 1.f / 6.f;    //  60 s at buildup 90 * dry 4
static constexpr float da_wet_pool_fill = 2.f;          // 180 s of FULL rain fills a puddle
static constexpr float da_wet_pool_drain = 5.f / 3.f;   // 600 s at buildup 90 * dry 4

// ONE integration per frame, from whichever binder happens to run first. Both of the binders
// below call this before reading the state: they are called per pass AND per object, and the
// frame marker is the only thing between that and wetness growing at a rate proportional to
// how much geometry is on screen. Splitting the state across two binders without a shared
// tick would have published one of them a frame stale, which is the same class of bug.
static void da_wet_tick()
{
    if (g_da_wet.marker == Device.dwFrame)
        return;
    g_da_wet.marker = Device.dwFrame;

    // The raw rain density stays raw regardless of the puddle master: the water shader scales
    // its own rain ripples by it, and the Minimum preset turning puddles off must not also
    // becalm the lakes. Only the liquid share of what falls wets anything (snow neither wets
    // the ground nor rings the lakes).
    const SPrecipState& precip = da_precip();
    g_da_wet.rain =
        (g_pGamePersistent ? g_pGamePersistent->Environment().CurrentEnv.rain_density : 0.f) * precip.liquid;
    const float rain_for_wetness = ps_r__puddles ? g_da_wet.rain : 0.f;

    if (g_da_rain_wetness_reset)
    {
        g_da_rain_wetness_reset = false;
        const float soaked = rain_for_wetness > 0.02f ? 1.f : 0.f;
        g_da_wet.film = soaked;
        g_da_wet.porous = soaked;
        g_da_wet.puddle = soaked;
    }

    if (ps_r__puddles && ps_r__puddles_force > 0.f)
    {
        // Hand-set wetness for checking looks - no minutes of waiting for buildup.
        g_da_wet.film = ps_r__puddles_force;
        g_da_wet.porous = ps_r__puddles_force;
        g_da_wet.puddle = ps_r__puddles_force;
    }
    else
    {
        const float dt = Device.fTimeDelta;
        const float buildup = _max(ps_r__puddles_buildup, EPS_S);
        const float dry = buildup * _max(ps_r__puddles_dry, EPS_S);
        if (rain_for_wetness > 0.02f)
        {
            // The 0.25 floor belongs to the film and to the soaking, not to the pool: a
            // drizzle wets the ground slower but it still wets it, while a drizzle genuinely
            // does not fill a puddle. That distinction is the whole reason the pool is its
            // own number.
            const float speed = 0.25f + 0.75f * rain_for_wetness;
            g_da_wet.film += dt * speed / (buildup * da_wet_film_rise);
            g_da_wet.porous += dt * speed / buildup;
            g_da_wet.puddle += dt * rain_for_wetness / (buildup * da_wet_pool_fill);
        }
        else if (precip.air_temp >= 0.f)
        {
            // Each dries on its own clock. The film goes first and the pool last, which is why
            // the ground stops shining long before the puddles are gone. Below freezing nothing
            // dries: the film, the soak and the pools freeze where they stand.
            g_da_wet.film -= dt / (dry * da_wet_film_fall);
            g_da_wet.porous -= dt / dry;
            g_da_wet.puddle -= dt / (dry * da_wet_pool_drain);
        }
        clamp(g_da_wet.film, 0.f, 1.f);
        clamp(g_da_wet.porous, 0.f, 1.f);
        clamp(g_da_wet.puddle, 0.f, 1.f);
    }

    g_da_rain_wetness = g_da_wet.puddle;
    g_da_wet.rain_params.set(g_da_wet.rain, g_da_wet.puddle, ps_r__puddles_size,
        float(ps_r__puddles_debug));

    // Published for gameplay: bullet/blast hits evaluate the same puddle mask the shader draws
    // (Environment::SamplePuddleMask), and that mask still reads rain_params.y - so gameplay
    // gets the standing water, which is the only kind it ever asked about.
    if (g_pGamePersistent)
    {
        g_pGamePersistent->Environment().eff_puddle_wet = g_da_wet.puddle;
        g_pGamePersistent->Environment().eff_puddle_size = ps_r__puddles_size;
    }
}

static class cl_rain_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        da_wet_tick();
        cmd_list.set_c(C, g_da_wet.rain_params);
    }
} binder_rain_params;

// The split wetness itself: x = film, y = porous saturation, z = standing water, w = rain
// falling right now.
static class cl_da_wetness : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        da_wet_tick();
        cmd_list.set_c(C, g_da_wet.film, g_da_wet.porous, g_da_wet.puddle, g_da_wet.rain);
    }
} binder_da_wetness;

// The life of one raindrop ring: the front runs at ~0.35 m/s and the packet is dead by 0.25 m.
// MUST match DA_RING_RADIUS / the cycle comment in shaders/r3/da_wetness.h - the shader counts
// in these cycles and never sees the seconds.
static constexpr float da_ring_cycle = 0.71f;
static constexpr float da_ring_wrap = 2048.f;

// Wet-surface controls: x = fill-map placement (r__puddle_fill), y = rain ring layers
// (r__rain_quality), z = ripple amplitude (r__puddles_ripple), w = the ring clock in cycles.
// Both new knobs ride the preset ladder; neither is a console opt-in.
//
// The clock is wrapped HERE and not left to the shader's frac(): fTimeGlobal grows without
// bound and a float loses a mantissa bit per doubling, so after a few hours of session the
// ring phase would quantise and the rain would step instead of running. Wrapping at a whole
// number of cycles means the wrap itself changes nothing anyone can see.
static class cl_da_wet_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float clock = fmodf(Device.fTimeGlobal / da_ring_cycle, da_ring_wrap);
        cmd_list.set_c(C, float(ps_r__puddle_fill), float(ps_r__rain_quality), ps_r__puddles_ripple,
            clock);
    }
} binder_da_wet_params;

// Puddle look: gloss, darkening factor, wet-ground gloss, ripple strength.
static class cl_da_puddle_look : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__puddles_gloss, ps_r__puddles_dark, ps_r__puddles_damp, ps_r__puddles_ripple);
    }
} binder_da_puddle_look;

// Puddle look 2: draw distance, edge hardness, rim strength, G-buffer half switch.
static class cl_da_puddle_look2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_r__puddles_dist), ps_r__puddles_edge, ps_r__puddles_rim,
            float(ps_r__puddles_gbuf));
    }
} binder_da_puddle_look2;

// Puddle look 3: rim width; three slots left for the future.
static class cl_da_puddle_look3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__puddles_rim_width, 0.f, 0.f, 0.f);
    }
} binder_da_puddle_look3;


// Haze: sky-coloured fog and the height layer, consumed by combine_1.ps. The value goes RAW:
// the shader branches on a 0.001 threshold and applies its own scale inside, so dividing here
// would put the whole working range under the branch's own cutoff. The master multiplies both
// halves; zero means "do nothing", which is the invariant every haze branch is written around -
// gating them with a define would double the shader cache instead.
static class cl_da_fog : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float k = ps_r__fog;
        cmd_list.set_c(C, ps_r__fog_sky * k, ps_r__fog_sky_mip, ps_r__fog_height * k,
            ps_r__fog_height_falloff);
    }
} binder_da_fog;

// Second haze constant: density ceiling, layer reference altitude, horizon flattening.
// (The sky-band experiment that lived in w is gone: painting the skydome by an altitude
// band read as a dirty stripe, and the mixer's scaled fog_far made every density metric
// unreliable. Silhouette convergence is solved from the OBJECT side instead - the mip fog
// in combine_1 now converges to the true skydome colour via da_sky_tint.)
static class cl_da_fog2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__fog_max, ps_r__fog_height_base, ps_r__fog_sky_flat, 0.f);
    }
} binder_da_fog2;

float da_sky_overcast(); // Blender_Recorder_StandartBinding.cpp

// Skydome tint for the sky-matched haze in combine_1: the dome is painted with the weather
// sky_color (per-vertex on the dome), NOT env_color - fog that converges to the sky must
// use the same tint or silhouettes converge to a colour the visible sky never had. The deck's
// pass then darkens a fogged overcast sky by w (da_clouds.ps), so the tint carries that too.
static class cl_da_sky_tint : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& env = g_pGamePersistent->Environment().CurrentEnv;
        const float overcast = da_sky_overcast();
        const float k = 1.f - overcast;
        cmd_list.set_c(C, env.sky_color.x * k, env.sky_color.y * k, env.sky_color.z * k, overcast);
    }
} binder_da_sky_tint;

// Cloud shadows (the sunmask hook in shadow.h): z = shadow density from the weather's
// cloudiness (clouds_color.w) - thin cirrus barely dims, a heavy deck cuts up to half the
// sun, and overcast kills the sun itself anyway - w = noise cells per cloud-projection UV
// tile (the sun pass supplies the m_sunmask projection; its 0.002 scale makes one UV
// = 500 m, so w=5 puts a shadow blob at ~100 m). Density zero short-circuits the branch.
static class cl_da_cloud_shadow : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& env = g_pGamePersistent->Environment();
        const float cover = clampr((env.CurrentEnv.clouds_color.w - 0.15f) * 1.3f, 0.f, 1.f);
        cmd_list.set_c(C, 0.f, 0.f, cover * 0.55f, 5.f);
    }
} binder_da_cloud_shadow;

// Tonemap tinting: y = white point, z = luminance-tonemap share, w = late-desaturation power.
// Consumed by tonemap() in common_functions.h; a zero constant reproduces stock exactly.
static class cl_da_tonemap_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, 0.f, ps_r__tonemap_white, ps_r__tonemap_hue, ps_r__tonemap_desat);
    }
} binder_da_tonemap_params;

// The GGX specular of the stock materials (lmodel.h): on, f0 per unit of gloss, its ceiling, smoothness per unit of gloss.
static class cl_da_spec : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_r__spec_ggx), ps_r__spec_f0, ps_r__spec_f0_max, ps_r__spec_smooth);
    }
} binder_da_spec;

// The local lights' falloff (da_light_falloff.h): the share of the inverse-square shape, its core, its gain.
static class cl_da_light_falloff : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__light_falloff, ps_r__light_falloff_core, ps_r__light_falloff_gain, 0.f);
    }
} binder_da_light_falloff;

// The decals' G-buffer pass (da_wmark_gbuf.ps): the bump of their coverage, the gloss of blood and of the rest, the
// frame's turn of the dither.
static class cl_da_wmark : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__wmark_gbuf > 1 ? -1.f : ps_r__wmark_bump, ps_r__wmark_gloss_blood, ps_r__wmark_gloss,
            float(Device.dwFrame & 63));
    }
} binder_da_wmark;

#if RENDER == R_R4
// The screen-space glossy reflections are this frame's (r4_rendertarget_phase_ssr.cpp): combine_1 reads them.
static class cl_da_ssr : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, RImplementation.Target && RImplementation.Target->ssr_ran() ? 1.f : 0.f, 0.f, 0.f, 0.f);
    }
} binder_da_ssr;
#endif

// Colour grade after the tonemap: saturation, the extra factor for greens, the olive pull and
// the contrast. Consumed by da_grade() in common_functions.h; a zero constant is a no-op.
static class cl_da_grade_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__grade_sat, ps_r__grade_green, ps_r__grade_olive, ps_r__grade_contrast);
    }
} binder_da_grade_params;

// Gamma/brightness/contrast for the final combine, packed the way CGammaControl::GenLUT
// consumes them. w flags "the hardware ramp is not in charge", which is every window mode now that the
// swap chain is never exclusive (dx11HW.cpp): the shader applies the sliders itself.
static class cl_da_gamma : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        constexpr bool rampDead = true;
        cmd_list.set_c(C, 1.f / _max(::ps_gamma, 0.1f), ::ps_brightness * 0.5f, ::ps_contrast * 0.5f,
            rampDead ? 1.f : 0.f);
    }
} binder_da_gamma;

// 1 while the rain's occlusion map is drawn: the crowns go into it at rest. Caught swaying at a new phase on each of the
// map's slow redraws (r3_R_rain.cpp), they reshuffled the wet and dry patches under the trees a few times a second.
static class cl_da_rest_pose : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const bool rest = RImplementation.get_context(cmd_list.context_id).o.rain_map;
        cmd_list.set_c(C, rest ? 1.f : 0.f, 0.f, 0.f, 0.f);
    }
} binder_da_rest_pose;

// Distant-vegetation billboard shading fix (lod.ps): hemi share, saturation, brightness.
static class cl_da_lod_tune : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__lod_hemi, ps_r__lod_sat, ps_r__lod_bright, 0.f);
    }
} binder_da_lod_tune;

// Steep parallax: fade start/end, depth, self-shadow strength.
static class cl_da_parallax : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__parallax_start, ps_r__parallax_stop, ps_r__parallax_depth,
            ps_r__parallax_shadow);
    }
} binder_da_parallax;

// Steep parallax: search steps max/min, sun-ray steps, debug mode.
static class cl_da_parallax2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_r__parallax_samples), float(ps_r__parallax_samples_min),
            float(ps_r__parallax_shadow_samples), float(ps_r__parallax_debug));
    }
} binder_da_parallax2;

// The samplers' anisotropy for the explicit level the steep parallax reads at: x = 1 / aniso^2.
static class cl_da_parallax3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float aniso = float(_max(_min(ps_r__tf_Anisotropic, 16), 1));
        cmd_list.set_c(C, 1.f / (aniso * aniso), 0.f, 0.f, 0.f);
    }
} binder_da_parallax3;

// Far ground variation: strength, 1/coarse step, fade start, fade end (end kept above start).
static class cl_da_macro_var : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__macro_var, 1.f / _max(ps_r__macro_var_scale, 1.f),
            ps_r__macro_var_start, _max(ps_r__macro_var_end, ps_r__macro_var_start + 1.f));
    }
} binder_da_macro_var;

// Far hue tint, macro relief, height splatting, mask jitter.
static class cl_da_macro_var2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__macro_tint, ps_r__macro_relief, ps_r__terrain_blend, ps_r__mask_jitter);
    }
} binder_da_macro_var2;

// Foliage albedo/gloss knobs for deffer_base_aref_*. Gloss travels SHIFTED BY ONE: the
// "zero constant = stock picture" invariant (archive shader against a new DLL) would
// otherwise eat the meaningful zero of the knob - so 0 = unbound, 1 = knob at zero.
// .y is reserved (their translucency bend needs the TAA pipeline we do not ship).
static class cl_da_foliage : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__foliage_gloss + 1.f, 0.f, ps_r__foliage_vibrance, ps_r__foliage_debleach);
    }
} binder_da_foliage;

static class cl_alpha_ref : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        // TODO: OGL: Implement AlphaRef.
#   if defined(USE_DX11)
        cmd_list.StateManager.BindAlphaRef(C);
#   endif
    }
} binder_alpha_ref;

// Defined in ResourceManager.cpp
IReader* open_shader(pcstr shader);

// Check shadow cascades type (old SOC/CS or new COP)
static bool must_enable_old_cascades()
{
    bool oldCascades = false;
#if RENDER != R_R1
    {
        IReader* accumSunNear = open_shader("accum_sun_near.ps");
        R_ASSERT3(accumSunNear, "Can't open shader", "accum_sun_near.ps");
        do
        {
            xr_string str(static_cast<cpcstr>(accumSunNear->pointer()), accumSunNear->length());

            pcstr begin = strstr(str.c_str(), "float4");
            if (!begin)
                break;

            begin = strstr(begin, "main");
            if (!begin)
                break;

            cpcstr end = strstr(begin, "SV_Target");
            if (!end)
                break;

            str.assign(begin, end);
            cpcstr ptr = str.data();

            if (strstr(ptr, "v2p_TL2uv"))
            {
                oldCascades = true;
            }
            else if (strstr(ptr, "v2p_volume"))
            {
                oldCascades = false;
            }
        } while (false);
        FS.r_close(accumSunNear);
    }
#endif
    return oldCascades;
}

// Returns true if compute shaders for HDAO Ultra exist
[[maybe_unused]] static bool ssao_hdao_cs_shaders_exist()
{
    IReader* hdao_cs      = open_shader("ssao_hdao.cs");
    IReader* hdao_cs_msaa = open_shader("ssao_hdao_msaa.cs");

    const bool exist      = hdao_cs && hdao_cs_msaa;

    FS.r_close(hdao_cs);
    FS.r_close(hdao_cs_msaa);

    return exist;
}

// The main render target, and the upscaler it is sized for: the SDK context starts once the
// targets exist, and when it cannot, the targets are made again at the display size.
static void create_main_target()
{
    RImplementation.Target = xr_new<CRenderTarget>();
#if RENDER == R_R4
    if (!da_upscaler_create())
    {
        xr_delete(RImplementation.Target);
        RImplementation.Target = xr_new<CRenderTarget>();
    }
    da_history_request_reset("renderer (re)started");
    // Frame generation starts at the display size once the targets exist.
    da_framegen_start();
#endif
}

//////////////////////////////////////////////////////////////////////////
// Just two static storage
void CRender::create()
{
    ZoneScoped;

    Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 0x12345678);

    // user.ltx has run: the season latches its texture folders (a safe point) and textures resolve
    // against them from the first one on.
    da_season_relatch();
    Resources->SyncTextureSeason();

    // user.ltx runs before this and carries preset-owned values from its own last save, below
    // the `_preset` line that would have set them. Replaying the preset here is what makes the
    // quality tier the one place those values come from.
    xrRender_apply_preset();

    m_skinning = -1;
    m_MSAASample = -1;

    // hardware
    o.mrt = (HW.Caps.raster.dwMRT_count >= 3);
    o.mrtmixdepth = (HW.Caps.raster.b_MRT_mixdepth);

    // Check for NULL render target support
    o.nullrt = false;

    /*
    if (o.nullrt)		{
    Msg				("* NULLRT supported and used");
    };
    */
    if (o.nullrt)
    {
        Msg("* NULLRT supported");

        //.	    _tzset			();
        //.		??? _strdate	( date, 128 );	???
        //.		??? if (date < 22-march-07)
        if (0)
        {
            u32 device_id = HW.Caps.id_device;
            bool disable_nullrt = false;
            switch (device_id)
            {
            case 0x190:
            case 0x191:
            case 0x192:
            case 0x193:
            case 0x194:
            case 0x197:
            case 0x19D:
            case 0x19E:
            {
                disable_nullrt = true; // G80
                break;
            }
            case 0x400:
            case 0x401:
            case 0x402:
            case 0x403:
            case 0x404:
            case 0x405:
            case 0x40E:
            case 0x40F:
            {
                disable_nullrt = true; // G84
                break;
            }
            case 0x420:
            case 0x421:
            case 0x422:
            case 0x423:
            case 0x424:
            case 0x42D:
            case 0x42E:
            case 0x42F:
            {
                disable_nullrt = true; // G86
                break;
            }
            }
            if (disable_nullrt)
                o.nullrt = false;
        }
        if (o.nullrt)
            Msg("* ...and used");
    }

    // SMAP / DST
    o.HW_smap_FETCH4 = FALSE;
    o.HW_smap = true;
    o.HW_smap_PCF = o.HW_smap;

    if (o.HW_smap)
    {
#if defined(USE_DX11)
        //	For ATI it's much faster on DX11 to use D32F format
        if (HW.Caps.id_vendor == 0x1002)
            o.HW_smap_FORMAT = D3DFMT_D32F_LOCKABLE;
        else
#endif
        {
            o.HW_smap_FORMAT = D3DFMT_D24X8;
        }
        Msg("* HWDST/PCF supported and used");
    }

    o.fp16_filter = true;
    o.fp16_blend = true;

    // emulate ATI-R4xx series
    if (strstr(Core.Params, "-r4xx"))
    {
        o.mrtmixdepth = FALSE;
        o.HW_smap = FALSE;
        o.HW_smap_PCF = FALSE;
        o.fp16_filter = FALSE;
        o.fp16_blend = FALSE;
    }

    VERIFY2(o.mrt && (HW.Caps.raster.dwInstructions >= 256), "Hardware doesn't meet minimum feature-level");
    if (o.mrtmixdepth)
        o.albedo_wo = FALSE;
    else if (o.fp16_blend)
        o.albedo_wo = FALSE;
    else
        o.albedo_wo = TRUE;

    // nvstencil on NV40 and up
    // nvstencil should be enabled only for GF 6xxx and GF 7xxx
    // if hardware support early stencil (>= GF 8xxx) stencil reset trick only
    // slows down.
    o.nvstencil = FALSE;
    if (strstr(Core.Params, "-nonvs"))
        o.nvstencil = FALSE;

    // nv-dbt
    o.nvdbt = false;

    if (o.nvdbt)
        Msg("* NV-DBT supported and used");

    o.ffp = false;

    // options (smap-pool-size)
    if (strstr(Core.Params, "-smap1024"))
        o.smapsize = 1024;
    else if (strstr(Core.Params, "-smap1536"))
        o.smapsize = 1536;
    else if (strstr(Core.Params, "-smap2048"))
        o.smapsize = 2048;
    else if (strstr(Core.Params, "-smap2560"))
        o.smapsize = 2560;
    else if (strstr(Core.Params, "-smap3072"))
        o.smapsize = 3072;
    else if (strstr(Core.Params, "-smap4096"))
        o.smapsize = 4096;
    else if (strstr(Core.Params, "-smap8192"))
        o.smapsize = 8192;
    else
        o.smapsize = ps_r2_smapsize;

    // gloss
    cpcstr g = strstr(Core.Params, "-gloss ");
    o.forcegloss = g ? TRUE : FALSE;
    if (g)
    {
        o.forcegloss_v = float(atoi(g + xr_strlen("-gloss "))) / 255.f;
    }

    // options
    o.bug = (strstr(Core.Params, "-bug")) ? TRUE : FALSE;
    o.sunfilter = (strstr(Core.Params, "-sunfilter")) ? TRUE : FALSE;
    //.	o.sunstatic			= (strstr(Core.Params,"-sunstatic"))?	TRUE	:FALSE	;
    o.sunstatic = ps_r2_sun_static;
    o.advancedpp = ps_r2_advanced_pp;
#if defined(USE_DX11)
    o.volumetricfog = ps_r2_ls_flags.test(R3FLAG_VOLUMETRIC_SMOKE);
#elif defined(USE_OGL)
    // TODO: OGL: temporary disabled, need to fix it
    o.volumetricfog = false;
#endif
    // -sjitter is a no-op: the accumulation shaders lost the jitter input it switched on, and
    // neither compiler builds them with it (dx12-features/dxc.md 6.2).
    o.sjitter = FALSE;
    o.depth16 = (strstr(Core.Params, "-depth16")) ? TRUE : FALSE;
    o.noshadows = (strstr(Core.Params, "-noshadows")) ? TRUE : FALSE;
    o.Tshadows = (strstr(Core.Params, "-tsh")) ? TRUE : FALSE;
    o.oldshadowcascades = must_enable_old_cascades() || ps_r2_ls_flags_ext.test(R2FLAGEXT_SUN_OLD);
#ifdef XR_NATIVE
    // Their passes (stub_notransform_2uv into accum_sun_near/far) do not link, and DirectX 12 and
    // Vulkan validate a pipeline as a whole: without this there would be no sun at all.
    if (o.oldshadowcascades)
    {
        Msg("! [render] the old sun cascades do not run on DirectX 12 and Vulkan - the current ones are used");
        o.oldshadowcascades = false;
    }
#endif
    o.distortion_enabled = (strstr(Core.Params, "-nodistort")) ? FALSE : TRUE;
    o.distortion = o.distortion_enabled;
    o.disasm = (strstr(Core.Params, "-disasm")) ? TRUE : FALSE;
    // -skinw is a no-op: SKIN_COLOR reads a member the model vertex shaders' input no longer has, and
    // neither compiler builds them with it (dx12-features/dxc.md 6.2).
    o.forceskinw = FALSE;

    o.ssao_blur_on = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_BLUR) && (ps_r_ssao != 0);
    o.ssao_opt_data = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_OPT_DATA) && (ps_r_ssao != 0);
    o.ssao_half_data = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HALF_DATA) && o.ssao_opt_data && (ps_r_ssao != 0);
#if defined(USE_DX11)
    o.ssao_hdao = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HDAO) && (ps_r_ssao != 0);
    // The ultra path dispatches a compute shader that writes rt_ssao_temp through a UAV, and the
    // UAV bind flag is only granted at feature level 11.0 (dx11SH_RT). A 10.x device still reports
    // ComputeShadersSupported for CS 4.x, so without this guard phase_hdao would bind a null UAV
    // and dispatch against it - undefined for the driver, and the device is lost mid-frame.
    o.ssao_ultra = HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0 && HW.ComputeShadersSupported &&
        ssao_hdao_cs_shaders_exist();
    o.ssao_hbao = !o.ssao_hdao && ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HBAO) && (ps_r_ssao != 0);
#elif defined(USE_OGL)
    // TODO: OGL: temporary disabled HBAO/HDAO, need to fix it
    o.ssao_hbao = false;
    o.ssao_hdao = false;
#else
#   error No graphics API selected or enabled!
#endif

    //	TODO: fix hbao shader to allow to perform per-subsample effect!
    if (o.ssao_hbao && HW.Caps.id_vendor == 0x1002)
        o.hbao_vectorized = true;
    else
        o.hbao_vectorized = false;

#if defined(USE_DX11)
    o.dx11_sm4_1 = ps_r2_ls_flags.test((u32)R3FLAG_USE_DX10_1);
    o.dx11_sm4_1 = o.dx11_sm4_1 && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1);
#elif defined(USE_OGL)
    o.dx11_sm4_1 = true;
#else
#   error No graphics API selected or enabled!
#endif

    //	MSAA option dependencies
#if defined(USE_DX11)
    o.msaa = !!ps_r3_msaa;
    o.msaa_samples = (1 << ps_r3_msaa);

    o.msaa_opt = ps_r2_ls_flags.test(R3FLAG_MSAA_OPT);
    o.msaa_opt = o.msaa_opt && o.msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1) ||
        o.msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0);

    // o.msaa_hybrid	= ps_r2_ls_flags.test(R3FLAG_MSAA_HYBRID);
    o.msaa_hybrid = ps_r2_ls_flags.test((u32)R3FLAG_USE_DX10_1);
    o.msaa_hybrid &= !o.msaa_opt && o.msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1);
#elif defined(USE_OGL)
    // TODO: OGL: temporary disabled, need to fix it
    o.msaa = false;
    o.msaa_samples = 0;
    o.msaa_opt = o.msaa;
    o.msaa_hybrid = false;
#else
#   error No graphics API selected or enabled!
#endif
    //	Allow alpha test MSAA for DX10.0

    // o.msaa_alphatest= ps_r2_ls_flags.test((u32)R3FLAG_MSAA_ALPHATEST);
    // o.msaa_alphatest= o.msaa_alphatest && o.msaa;

    // o.msaa_alphatest_atoc= (o.msaa_alphatest && !o.msaa_opt && !o.msaa_hybrid);

    o.msaa_alphatest = 0;
    if (o.msaa)
    {
        if (o.msaa_opt || o.msaa_hybrid)
        {
            if (ps_r3_msaa_atest == 1)
                o.msaa_alphatest = MSAA_ATEST_DX10_1_ATOC;
            else if (ps_r3_msaa_atest == 2)
                o.msaa_alphatest = MSAA_ATEST_DX10_1_NATIVE;
        }
        else
        {
            if (ps_r3_msaa_atest)
                o.msaa_alphatest = MSAA_ATEST_DX10_0_ATOC;
        }
    }

    o.gbuffer_opt = ps_r2_ls_flags.test(R3FLAG_GBUFFER_OPT);

    o.minmax_sm = ps_r3_minmax_sm;
    o.minmax_sm_screenarea_threshold = 1600 * 1200;

#if defined(USE_DX11)
    o.tessellation =
        HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0 && ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION);
    o.support_rt_arrays = true;
#else
    o.support_rt_arrays = false;
#endif

    if (o.minmax_sm == MMSM_AUTODETECT)
    {
        o.minmax_sm = MMSM_OFF;

        //	AMD device
        if (HW.Caps.id_vendor == 0x1002)
        {
            if (ps_r_sun_quality >= 3)
                o.minmax_sm = MMSM_AUTO;
            else if (ps_r_sun_shafts >= 2)
            {
                o.minmax_sm = MMSM_AUTODETECT;
                //	Check resolution in runtime in use_minmax_sm_this_frame
                o.minmax_sm_screenarea_threshold = 1600 * 1200;
            }
        }

        //	NVidia boards
        if (HW.Caps.id_vendor == 0x10DE)
        {
            if (ps_r_sun_shafts >= 2)
            {
                o.minmax_sm = MMSM_AUTODETECT;
                //	Check resolution in runtime in use_minmax_sm_this_frame
                o.minmax_sm_screenarea_threshold = 1280 * 1024;
            }
        }
    }

    // constants
    Resources->RegisterConstantSetup("parallax", &binder_parallax);
    Resources->RegisterConstantSetup("water_intensity", &binder_water_intensity);
    Resources->RegisterConstantSetup("sun_shafts_intensity", &binder_sun_shafts_intensity);
    Resources->RegisterConstantSetup("da_sss", &binder_da_sss);
    Resources->RegisterConstantSetup("rain_params", &binder_rain_params);
    Resources->RegisterConstantSetup("da_fog", &binder_da_fog);
    Resources->RegisterConstantSetup("da_fog2", &binder_da_fog2);
    Resources->RegisterConstantSetup("da_sky_tint", &binder_da_sky_tint);
    Resources->RegisterConstantSetup("da_cloud_shadow", &binder_da_cloud_shadow);
    Resources->RegisterConstantSetup("da_tonemap_params", &binder_da_tonemap_params);
    Resources->RegisterConstantSetup("da_spec", &binder_da_spec);
    Resources->RegisterConstantSetup("da_light_falloff", &binder_da_light_falloff);
    Resources->RegisterConstantSetup("da_wmark", &binder_da_wmark);
#if RENDER == R_R4
    da_particle_light_register(*Resources);
    Resources->RegisterConstantSetup("da_ssr", &binder_da_ssr);
#endif
    Resources->RegisterConstantSetup("da_grade_params", &binder_da_grade_params);
    Resources->RegisterConstantSetup("da_gamma", &binder_da_gamma);
    Resources->RegisterConstantSetup("da_rest_pose", &binder_da_rest_pose);
    Resources->RegisterConstantSetup("da_lod_tune", &binder_da_lod_tune);
    Resources->RegisterConstantSetup("da_foliage", &binder_da_foliage);
    Resources->RegisterConstantSetup("da_macro_var", &binder_da_macro_var);
    Resources->RegisterConstantSetup("da_macro_var2", &binder_da_macro_var2);
    Resources->RegisterConstantSetup("da_parallax", &binder_da_parallax);
    Resources->RegisterConstantSetup("da_parallax2", &binder_da_parallax2);
    Resources->RegisterConstantSetup("da_parallax3", &binder_da_parallax3);
    Resources->RegisterConstantSetup("da_puddle_look", &binder_da_puddle_look);
    Resources->RegisterConstantSetup("da_puddle_look2", &binder_da_puddle_look2);
    Resources->RegisterConstantSetup("da_puddle_look3", &binder_da_puddle_look3);
    Resources->RegisterConstantSetup("da_wetness", &binder_da_wetness);
    Resources->RegisterConstantSetup("da_wet_params", &binder_da_wet_params);
    Resources->RegisterConstantSetup("pos_decompression_params", &binder_pos_decompress_params);
    Resources->RegisterConstantSetup("pos_decompression_params2", &binder_pos_decompress_params2);
    Resources->RegisterConstantSetup("m_AlphaRef", &binder_alpha_ref);
#if defined(USE_DX11)
    Resources->RegisterConstantSetup("triLOD", &binder_LOD);
    Resources->RegisterConstantSetup("da_fade", &binder_da_fade);
#endif

#if RENDER == R_R4
    // Before any back buffer view exists: the swap chain a frame generation backend presents
    // through replaces the plain one here.
    da_framegen_switch();
    // The ray tracing device part goes before the targets, which size its own by its availability.
    da_rt_device_create();
#endif
    create_main_target(); // Main target
#if defined(USE_DX11)
    GpuTimers.OnDeviceCreate();
#endif

    Models = xr_new<CModelPool>();
    PSLibrary.OnCreate();
    HWOCC.occq_create(occq_size);

    rmNormal(RCache);
    q_sync_point.Create();

    //	TODO: OGL: Implement FluidManager.
#if defined(USE_DX11)
    //	Taller than it is wide: a campfire needs a metre of flame and a couple more of plume.
    FluidManager.Initialize(64, 96, 64);
    //	FluidManager.Initialize( 100, 100, 100 );
    FluidManager.SetScreenSize(Device.dwRenderWidth, Device.dwRenderHeight);
#endif
}

#if RENDER == R_R4
void CRender::CaptureMenuFrame() { da_menu_frame_request(); }
#endif

void CRender::destroy()
{
#if defined(USE_DX11)
    flush_gamesave_screenshots();
    FluidManager.Destroy();
#endif
    q_sync_point.Destroy();
    HWOCC.occq_destroy();
    xr_delete(Models);
#if defined(USE_DX11)
    GpuTimers.OnDeviceDestroy();
#endif
#if RENDER == R_R4
    // The SDK contexts go before the targets they were created for.
    da_upscaler_destroy();
    da_framegen_destroy();
    // The blades, the snow and the ground window: their GPU objects and named textures go while the
    // resource manager that made them is alive.
    da_trees_bake_destroy();
    da_veg_destroy();
    // The light volumes' shader and default projector (a file-scope state: left to the DLL's unload, they reached
    // the resource manager after it was gone).
    da_lv_reset();
    da_grass_destroy();
    da_hzb_destroy();
    da_clusters_destroy();
    // (After the model pool: the models gave their chains back.)
    da_autolod_destroy();
    da_snow_destroy();
    da_menu_frame_destroy();
    da_ui_picture_destroy();
#endif
    xr_delete(Target);
#if RENDER == R_R4
    da_rt_device_destroy();
#endif
    PSLibrary.OnDestroy();
    Device.seqFrame.Remove(this);
}

void CRender::reset_begin()
{
    ZoneScoped;
    // Wait for tasks to be done
    r_main.sync();
    r_sun.sync();
    r_sun_old.sync();
#if RENDER != R_R2
    r_rain.sync();
#endif

#if RENDER == R_R4
    // Frame generation stops while its hudless target and the scene surfaces still exist.
    da_framegen_stop();
#endif
    Resources->reset_begin();

#if RENDER != R_R4
    // Update incremental shadowmap-visibility solver
    // BUG-ID: 10646
    {
        u32 it = 0;
        for (it = 0; it < Lights_LastFrame.size(); it++)
        {
            if (0 == Lights_LastFrame[it])
                continue;
            try
            {
                for (int id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
                    Lights_LastFrame[it]->svis[id].resetoccq();
            }
            catch (...)
            {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }
        }
        Lights_LastFrame.clear();
    }
#endif

    //AVO: let's reload details while changed details options on vid_restart
    if (b_loaded && (dm_current_size != dm_size ||
        !fsimilar(ps_r__Detail_density, ps_current_detail_density) ||
        !fsimilar(ps_r__Detail_height, ps_current_detail_height)))
    {
#if RENDER == R_R4
        // The blades point into the detail slots: they go first and come back after the reload.
        da_grass_level_unload();
#endif
        if (Details)
            Details->Unload();
        xr_delete(Details);
    }
    //-AVO

#if defined(USE_DX11)
    GpuTimers.OnDeviceDestroy();
#endif
#if RENDER == R_R4
    // The SDK context goes before the targets it was created for, and so do ray tracing's.
    da_upscaler_destroy();
    da_rt_reset_begin();
#endif
    xr_delete(Target);
#if RENDER == R_R4
    // Every render target surface is released now (Resources->reset_begin, the target above):
    // no back buffer view is left, so frame generation may rebuild the swap chain here, before
    // HW.Reset resizes it and reset_end wraps its buffers again.
    da_framegen_switch();
#endif
    HWOCC.occq_destroy();
    q_sync_point.Destroy();
}

void CRender::reset_end()
{
    ZoneScoped;
    q_sync_point.Create();
    HWOCC.occq_create(occq_size);

    create_main_target();
#if RENDER == R_R4
    da_rt_reset_end();
#endif
#if defined(USE_DX11)
    GpuTimers.OnDeviceCreate();
#endif

    //AVO: let's reload details while changed details options on vid_restart
    if (b_loaded && (dm_current_size != dm_size ||
        !fsimilar(ps_r__Detail_density, ps_current_detail_density) ||
        !fsimilar(ps_r__Detail_height, ps_current_detail_height)))
    {
        Details = xr_new<CDetailManager>();
        Details->Load();
#if RENDER == R_R4
        da_grass_level_load();
#endif
    }
    //-AVO

#if defined(USE_DX11)
    FluidManager.SetScreenSize(Device.dwRenderWidth, Device.dwRenderHeight);
#endif

    cleanup_contexts();

    // Set this flag true to skip the first render frame,
    // that some data is not ready in the first frame (for example device camera position)
    m_bFirstFrameAfterReset = true;
}

void CRender::OnCameraUpdated()
{
    ZoneScoped;

    // RT latch first: the temporal state asks it whether this frame draws motion vectors.
#if RENDER == R_R4
    da_rt_frame_begin();
#endif
    // This frame's jitter and history state, before the engine hands the view to the contexts.
    da_temporal_frame_begin();

    // Frustum
    ViewBase.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

#if RENDER == R_R4
    // The snow's passes, windows and constants of this frame, before Calculate starts the sun cascades
    // that read them.
    da_snow_frame_publish();
#endif

    if (g_pGamePersistent->MainMenuActiveOrLevelNotExist())
        return;

    // A frame that never reached the sync in Calculate left its occlusion task unjoined:
    // two of them would rasterize into the same HOM buffers at once.
    if (ProcessHOMTask)
        TaskScheduler->Wait(*ProcessHOMTask);
    ProcessHOMTask = &HOM.DispatchMTRender();
    if (Details)
    {
        Details->UpdateRenderState();
        Details->DispatchMTCalc();
    }
}

void CRender::OnFrame()
{
    ZoneScoped;

    // The season latched other texture folders (a menu, a level load, a new choice): what they change
    // reloads before this frame binds anything. Grass, snow and details follow da_season_day() on their own.
    Resources->SyncTextureSeason();

#if defined(USE_DX11)
    ProcessGamesaveScreenshots();
    VideoCaptureTick();
#endif

    Models->DeleteQueue();

    if (g_pGamePersistent->MainMenuActiveOrLevelNotExist())
        return;
}

#ifdef USE_OGL
IRender::RenderContext CRender::GetCurrentContext() const
{
    return HW.GetCurrentContext();
}

void CRender::MakeContextCurrent(RenderContext context)
{
    R_ASSERT3(HW.MakeContextCurrent(context) == 0,
        "Failed to switch OpenGL context", SDL_GetError());
}
#endif

// Implementation
IRender_ObjectSpecific* CRender::ros_create(IRenderable* parent) { return xr_new<CROS_impl>(); }
void CRender::ros_destroy(IRender_ObjectSpecific*& p) { xr_delete(p); }
IRenderVisual* CRender::model_Create(LPCSTR name, IReader* data) { return Models->Create(name, data); }
IRenderVisual* CRender::model_CreateChild(LPCSTR name, IReader* data) { return Models->CreateChild(name, data); }
IRenderVisual* CRender::model_Duplicate(IRenderVisual* V) { return Models->Instance_Duplicate((dxRender_Visual*)V); }

void CRender::model_Delete(IRenderVisual*& V, bool bDiscard)
{
    dxRender_Visual* pVisual = (dxRender_Visual*)V;
    Models->Delete(pVisual, bDiscard);
    V = nullptr;
}

IRender_DetailModel* CRender::model_CreateDM(IReader* F)
{
    CDetail* D = xr_new<CDetail>();
    D->Load(F);
    return D;
}

void CRender::model_Delete(IRender_DetailModel*& F)
{
    if (F)
    {
        CDetail* D = (CDetail*)F;
        D->Unload();
        xr_delete(D);
        F = nullptr;
    }
}

IRenderVisual* CRender::model_CreatePE(LPCSTR name)
{
    PS::CPEDef* SE = PSLibrary.FindPED(name);
    R_ASSERT3(SE, "Particle effect doesn't exist", name);
    return Models->CreatePE(SE);
}

IRenderVisual* CRender::model_CreateParticles(LPCSTR name)
{
    PS::CPEDef* SE = PSLibrary.FindPED(name);
    if (SE)
        return Models->CreatePE(SE);

    PS::CPGDef* SG = PSLibrary.FindPGD(name);
    if (!SG)
    {
        // A name that is in neither table is mod data (or a texture path in a config); a group
        // compiled from a null definition dereferences it at the first GetTimeLimit. The
        // caller (CParticlesObject::Init) treats a null visual as "no effect".
        Msg("! Particle effect or group [%s] does not exist in particles.xr", name);
        return nullptr;
    }
    return Models->CreatePG(SG);
}
void CRender::models_Prefetch() { Models->Prefetch(); }
void CRender::models_Clear(bool b_complete) { Models->ClearPool(b_complete); }
// A level piece's visuals name the piece's own tables (r2_loader.cpp checks every id before they load).
ref_shader CRender::getShader(int id)
{
    if (PieceTables* piece = s_piece_loading)
        return piece->shaders[id];
    VERIFY(id < int(Shaders.size()));
    return Shaders[id];
}
IRenderVisual* CRender::getVisual(int id)
{
    if (PieceTables* piece = s_piece_loading)
        return piece->visuals[id];
    VERIFY(id < int(Visuals.size()));
    return Visuals[id];
}

VertexElement* CRender::getVB_Format(int id, bool alternative)
{
    if (PieceTables* piece = s_piece_loading)
        return (alternative ? piece->xDC : piece->nDC)[id].begin();
    if (alternative)
    {
        VERIFY(id < int(xDC.size()));
        return xDC[id].begin();
    }
    VERIFY(id < int(nDC.size()));
    return nDC[id].begin();
}

VertexStagingBuffer* CRender::getVB(int id, bool alternative)
{
    if (PieceTables* piece = s_piece_loading)
        return &(alternative ? piece->xVB : piece->nVB)[id];
    if (alternative)
    {
        VERIFY(id<int(xVB.size()));
        return &xVB[id];
    }
    VERIFY(id < int(nVB.size()));
    return &nVB[id];
}

IndexStagingBuffer* CRender::getIB(int id, bool alternative)
{
    if (PieceTables* piece = s_piece_loading)
        return &(alternative ? piece->xIB : piece->nIB)[id];
    if (alternative)
    {
        VERIFY(id < int(xIB.size()));
        return &xIB[id];
    }
    VERIFY(id < int(nIB.size()));
    return &nIB[id];
}

FSlideWindowItem* CRender::getSWI(int id)
{
    if (PieceTables* piece = s_piece_loading)
        return &piece->swis[id];
    VERIFY(id < int(SWIs.size()));
    return &SWIs[id];
}

IRender_Light* CRender::light_create() { return Lights.Create(); }
IRender_Glow* CRender::glow_create() { return xr_new<CGlow>(); }
bool CRender::occ_visible(vis_data& P) { return HOM.visible(P); }
bool CRender::occ_visible(sPoly& P) { return HOM.visible(P); }
bool CRender::occ_visible(Fbox& P) { return HOM.visible(P); }
void CRender::add_Visual(u32 context_id, IRenderable* root, IRenderVisual* V, Fmatrix& m)
{
    // TODO: this whole function should be replaced by a list of renderables+xforms returned from `renderable_Render` call
    auto& dsgraph = get_context(context_id);
    if (dsgraph.o.rt_skip_traced && da_rt_traced_visual(V))
        return;
    if (dsgraph.o.mirror_actor && root)
    {
        // A reflection through the plane of the root's right axis: on the body (the root's own xform) it is a mirror
        // of its local x, and the weapon and gear move to the other hand with it.
        const Fmatrix& base = root->GetRenderData().xform;
        Fvector n = base.i;
        n.normalize_safe();
        const float plane = base.c.dotproduct(n);
        Fmatrix mirrored = m;
        mirrored.i.mad(n, -2.f * mirrored.i.dotproduct(n));
        mirrored.j.mad(n, -2.f * mirrored.j.dotproduct(n));
        mirrored.k.mad(n, -2.f * mirrored.k.dotproduct(n));
        mirrored.c.mad(n, -2.f * (mirrored.c.dotproduct(n) - plane));
        dsgraph.add_leafs_dynamic(root, (dxRender_Visual*)V, mirrored);
        return;
    }
    dsgraph.add_leafs_dynamic(root, (dxRender_Visual*)V, m);
}
void CRender::add_StaticWallmark(ref_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* verts)
{
    VERIFY2(T, "Invalid static wallmark triangle");
    if (T->suppress_wm)
        return;
    VERIFY2(_valid(P) && _valid(s) && verts && (s > EPS_L), "Invalid static wallmark params");
    if (!Wallmarks)
        return;
    Wallmarks->AddStaticWallmark(T, verts, P, &*S, s);
}

void CRender::add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V)
{
    dxWallMarkArray* pWMA = (dxWallMarkArray*)pArray;
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_StaticWallmark(*pShader, P, s, T, V);
}

void CRender::add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V)
{
    dxUIShader* pShader = (dxUIShader*)&*S;
    add_StaticWallmark(pShader->hShader, P, s, T, V);
}

void CRender::clear_static_wallmarks()
{
    if (Wallmarks)
        Wallmarks->clear();
}
void CRender::add_SkeletonWallmark(intrusive_ptr<CSkeletonWallmark> wm)
{
    if (Wallmarks)
        Wallmarks->AddSkeletonWallmark(wm);
}
void CRender::add_SkeletonWallmark(
    const Fmatrix* xf, CKinematics* obj, ref_shader& sh, const Fvector& start, const Fvector& dir, float size)
{
    if (!Wallmarks)
        return;
    Wallmarks->AddSkeletonWallmark(xf, obj, sh, start, dir, size);
}
void CRender::add_SkeletonWallmark(
    const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, const Fvector& start, const Fvector& dir, float size)
{
    dxWallMarkArray* pWMA = (dxWallMarkArray*)pArray;
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_SkeletonWallmark(xf, (CKinematics*)obj, *pShader, start, dir, size);
}

void CRender::rmNear(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = {
        0, 0, Target->get_width(cmd_list), Target->get_height(cmd_list), 0.f, r2_hud_depth_limit };
    cmd_list.SetViewport(viewport);
}

void CRender::rmFar(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = { 0, 0, Target->get_width(cmd_list), Target->get_height(cmd_list), 0.99999f, 1.f };
    cmd_list.SetViewport(viewport);
}

void CRender::rmNormal(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = { 0, 0, Target->get_width(cmd_list), Target->get_height(cmd_list), 0.f, 1.f };
    cmd_list.SetViewport(viewport);
}

void CRender::SetPostProcessParams(const SPPInfo& ppi)
{
    Target->set_blur(ppi.blur);
    Target->set_gray(ppi.gray);

    Target->set_duality_h(ppi.duality.h);
    Target->set_duality_v(ppi.duality.v);

    Target->set_noise(ppi.noise.intensity);
    Target->set_noise_scale(ppi.noise.grain);
    Target->set_noise_fps(ppi.noise.fps);

    Target->set_color_base(ppi.color_base);
    Target->set_color_gray(ppi.color_gray);
    Target->set_color_add(ppi.color_add);

    Target->set_cm_imfluence(ppi.cm_influence);
    Target->set_cm_interpolate(ppi.cm_interpolate);
    Target->set_cm_textures(ppi.cm_tex1, ppi.cm_tex2);
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CRender::CRender()
    : Sectors_xrc("render")
{
}

CRender::~CRender() {}

void CRender::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    D3DXRenderBase::DumpStatistics(font, alert);
    Stats.FrameEnd();
    font.OutNext("Lights:");
    font.OutNext("- total:      %u", Stats.l_total);
    font.OutNext("- visible:    %u", Stats.l_visible);
    font.OutNext("- shadowed:   %u", Stats.l_shadowed);
    font.OutNext("- unshadowed: %u", Stats.l_unshadowed);
    font.OutNext("Shadow maps:");
    font.OutNext("- used:       %d", Stats.s_used);
    font.OutNext("- merged:     %d", Stats.s_merged - Stats.s_used);
    font.OutNext("- finalclip:  %d", Stats.s_finalclip);
    u32 ict = Stats.ic_total + Stats.ic_culled;
    font.OutNext("ICULL:        %03.1f", 100.f * f32(Stats.ic_culled) / f32(ict ? ict : 1));
    font.OutNext("- visible:    %u", Stats.ic_total);
    font.OutNext("- culled:     %u", Stats.ic_culled);
    Stats.FrameStart();
    HOM.DumpStatistics(font, alert);
    Sectors_xrc.DumpStatistics(font, alert);
}
} // namespace xray::render::RENDER_NAMESPACE
