#include "stdafx.h"
#include "xrEngine/Environment.h"
#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/blenders/uber_deffer.h"
#include "Layers/Vulkan/Render/blenders/blender_light_marker.h"
#include "Layers/Vulkan/Render/blenders/blender_light_mask.h"
#include "Layers/Vulkan/Render/blenders/blender_light_reflected.h"
#include "Layers/Vulkan/Render/blenders/blender_combine.h"
#include "Layers/Vulkan/Render/blenders/blender_smaa.h"
#include "Layers/Vulkan/Render/blenders/RainBlender.h"

#    include "Layers/Vulkan/Render/blenders/blender_hud_shadow.h"
#    include "Layers/Vulkan/Render/blenders/blender_da_flash.h"
#    include "Layers/Vulkan/Render/blenders/blender_da_upscale.h"
#    include "Layers/Vulkan/Render/blenders/blender_da_smap_cache.h"
#    include "Layers/Vulkan/Deferred/da_smap_cache.h"
#    include "Layers/Vulkan/Deferred/da_light_grid.h"
#    include "Layers/Vulkan/Deferred/da_light_volumes.h"
#    include "Layers/Vulkan/Deferred/da_upscaler.h"
#    include "Layers/Vulkan/Deferred/da_vrs.h"
#    include "Layers/Vulkan/Deferred/da_rt.h"

// Ripple-field resolution the preset picked (0 = the analytic ring path only): the target pair
// is created at that size, so a preset change takes effect on renderer restart like the rest of
// the create-time ladder. Defined in xr_ioc_cmd.cpp - both DLLs read it.
extern int ps_r__water_ripple;
// The size the pair was ACTUALLY created at, 0 when none was. Everything that has to agree with
// the targets - the CPU's ripple window, the sim's own texel count - reads this one and not the
// wish above, which a live preset change moves out from under them.
extern int ps_r__water_ripple_active;
// The visor's drop field, and the width it was actually created at. Same contract as the ripple
// pair above: the ladder is read once, here, and everything that has to agree with the target
// reads back what was made rather than what the console currently wishes for.
extern int ps_r__visor_drops;
extern int ps_r__visor_drops_active;
extern int ps_r2_lenswater;

namespace xray::render
{
IReader* open_shader(pcstr shader);

// r4_water_field.cpp: the baked field is a plain texture, not a target, so its lifetime is
// managed there and only bracketed here.
extern void da_water_field_create_placeholder();
extern void da_water_field_release();

// 2D texgen (texture adjustment matrix)
void CRenderTarget::u_compute_texgen_screen(CBackend& cmd_list, Fmatrix& m_Texgen)
{
    Fmatrix m_TexelAdjust =
    {
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f
};

    m_Texgen.mul(m_TexelAdjust, cmd_list.xforms.m_wvp);
}

u8 fpack(float v)
{
    s32 _v = iFloor(((v + 1) * .5f) * 255.f + .5f);
    clamp(_v, 0, 255);
    return u8(_v);
}

u8 fpackZ(float v)
{
    s32 _v = iFloor(_abs(v) * 255.f + .5f);
    clamp(_v, 0, 255);
    return u8(_v);
}

Fvector vunpack(s32 x, s32 y, s32 z)
{
    Fvector pck;
    pck.x = (float(x) / 255.f - .5f) * 2.f;
    pck.y = (float(y) / 255.f - .5f) * 2.f;
    pck.z = -float(z) / 255.f;
    return pck;
}

Fvector vunpack(const Ivector& src)
{
    return vunpack(src.x, src.y, src.z);
}

Ivector vpack(const Fvector& src)
{
    Fvector _v;
    int bx = fpack(src.x);
    int by = fpack(src.y);
    int bz = fpackZ(src.z);
    // dumb test
    float e_best = flt_max;
    int r = bx, g = by, b = bz;
#ifdef DEBUG
    int d = 0;
#else
    int d = 3;
#endif
    for (int x = _max(bx - d, 0); x <= _min(bx + d, 255); x++)
        for (int y = _max(by - d, 0); y <= _min(by + d, 255); y++)
            for (int z = _max(bz - d, 0); z <= _min(bz + d, 255); z++)
            {
                _v = vunpack(x, y, z);
                float m = _v.magnitude();
                float me = _abs(m - 1.f);
                if (me > 0.03f)
                    continue;
                _v.div(m);
                float e = _abs(src.dotproduct(_v) - 1.f);
                if (e < e_best)
                {
                    e_best = e;
                    r = x, g = y, b = z;
                }
            }
    Ivector ipck;
    ipck.set(r, g, b);
    return ipck;
}

namespace
{
constexpr pcstr gvk_RT_sun_tile = "$user$gvk_sun_tile";
constexpr pcstr gvk_RT_sun_mm = "$user$gvk_sun_mm";

// The sun's accumulation with the exact early-out (CRenderTarget::SunElement). A near or middle cascade takes two passes:
// its seam's discard alone, which marks the stencil, then its light without a discard, under early depth and stencil
// tests: in one pass the discard would hold the tests back until the whole filter had run for every pixel the cascade's
// box covers on the screen, most of them another cascade's.
class CBlender_gvk_sun final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the sun accumulation with the exact early-out"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }

    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);

        // Added to what is there: in the band of a seam two cascades' shares make the light.
        const auto lighting = [&C](pcstr pixel, bool is_far)
        {
            C.r_Pass("accum_sun", pixel, false, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            if (!is_far)
                C.PassSET_ZB(TRUE, FALSE, TRUE);
            C.r_dx11Texture("s_position", r2_RT_P);
            C.r_dx11Texture("s_diffuse", r2_RT_albedo);
            C.r_dx11Texture("s_material", r2_material);
            C.r_dx11Texture("s_accumulator", r2_RT_accum);
            C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
            C.r_dx11Texture("s_smap", r2_RT_smap_depth);
            // Ray traced sun shadow (raytracing.md 3.5); a name without a surface where RT is off.
            C.r_dx11Texture("s_rt_sun", r2_RT_rt_sun);
            C.r_dx11Texture("s_sun_mm", gvk_RT_sun_mm);
            C.r_dx11Sampler("smp_nofilter");
            C.r_dx11Sampler("smp_material");
            C.r_dx11Sampler("smp_linear");
            jitter(C);
            const u32 s = C.r_dx11Sampler("smp_smap");
            if (is_far && s != u32(-1))
            {
                C.i_Address(s, gvk::TADDRESS_BORDER);
                C.i_BorderColor(s, gvk::COLOR_ARGB(255, 255, 255, 255));
            }
            C.r_End();
        };

        switch (C.iElement)
        {
        case CRenderTarget::SunLight: lighting("accum_sun_all_light", false); break;
        case CRenderTarget::SunSeam: lighting("accum_sun_all_seam", false); break;
        case CRenderTarget::SunFar: lighting("accum_sun_all_far", true); break;
        case CRenderTarget::SunBlocks:
            C.r_Pass("da_fullscreen", "gvk_sun_minmax", FALSE, FALSE, FALSE);
            C.r_dx11Texture("s_smap", r2_RT_smap_depth);
            C.r_dx11Sampler("smp_nofilter");
            C.r_End();
            break;
        case CRenderTarget::SunBlocksSpread:
            C.r_Pass("da_fullscreen", "gvk_sun_minmax_dilate", FALSE, FALSE, FALSE);
            C.r_dx11Texture("s_sun_tile", gvk_RT_sun_tile);
            C.r_End();
            break;
        }
    }
};
} // namespace

CRenderTarget::CRenderTarget()
{
    if (!strstr(Core.Params, "-smap"))
        RImplementation.o.smapsize = ps_r2_smapsize;

    RImplementation.m_SMAPSize = RImplementation.o.smapsize;
    RImplementation.o.rain_smapsize = ps_r3_dyn_wet_surf_sm_res;

    const auto& options = RImplementation.o;

    param_blur = 0.f;
    param_gray = 0.f;
    param_noise = 0.f;
    param_duality_h = 0.f;
    param_duality_v = 0.f;
    param_noise_fps = 25.f;
    param_noise_scale = 1.f;

    im_noise_time = 1.0f / 100.0f;
    im_noise_shift_w = 0;
    im_noise_shift_h = 0;

    param_color_base = color_rgba(127, 127, 127, 0);
    param_color_gray = color_rgba(85, 85, 85, 0);
    param_color_add.set(0.0f, 0.0f, 0.0f);

    dwAccumulatorClearMark = 0;

    // NORMAL
    {
        // The upscaler (r__fsr / r__dlss) decides the render size first: every scene target below
        // is that size, the back buffer, the base depth and the targets after the upscale are the
        // display size. Without an upscaler both are the display size.
        da_update_render_size();
        const bool upscale = da_upscaler_active();
        const u32 dw = Device.dwWidth, dh = Device.dwHeight;
        u32 w = Device.dwRenderWidth, h = Device.dwRenderHeight;
        const bool hdr = HW.OutputIsHdr();
        u32 frame_options = da_rt_frame_options();
        if (upscale)
            frame_options |= FrameUpscale;
        if (hdr)
            frame_options |= FrameHdr;
        if (options.advancedpp)
            frame_options |= FrameAdvanced;
        frame_memory = xr_make_unique<FrameMemory>(FrameSetup{frame_options, w, h, dw, dh});

        rt_Base.resize(HW.BackBufferCount);
        for (u32 i = 0; i < HW.BackBufferCount; i++)
        {
            string32 temp;
            xr_sprintf(temp, "%s%u", r2_RT_base, i);
            if (hdr)
                rt_Base[i].create(temp, dw, dh, gvk::FMT_A16B16G16R16F, 1);
            else
                rt_Base[i].create(temp, dw, dh, HW.Caps.fTarget, 1, { CRT::CreateBase });
        }
        if (hdr)
            rt_Output.create(r2_RT_output "0", dw, dh, HW.Caps.fTarget, 1, { CRT::CreateBase });
        rt_Base_Depth.create(r2_RT_base_depth, dw, dh, HW.Caps.fDepth, 1, { CRT::CreateBase });

        // An upscaler reads the scene depth while the base depth is written from it, so the two are
        // separate targets then even at a 1:1 ratio.
        if (upscale)
            rt_Render_Depth.create(r2_RT_render_depth, w, h, HW.Caps.fDepth, 1);
        else
            rt_Render_Depth = rt_Base_Depth;

        rt_Position.create(r2_RT_P, w, h, gvk::FMT_A16B16G16R16F, 1);
        // Scene-grab target for water SSLR ("$user$ssr", bound to s_image by effects_water.s).
        rt_SSR.create(*frame_memory, FrameTarget::SceneGrab);
        // The baked water map is the answer to "is there water at this XZ, at what height, over
        // what bed, how far is the bank" that the surface, the underwater pass, the caustics and
        // the ripple boundaries all need. It is NOT a render target - nothing draws into it - so
        // it is uploaded as a plain texture by r4_water_field.cpp. All that happens here is the
        // placeholder that makes the name resolve before any level has been baked.
        da_water_field_create_placeholder();
        // The ripple field rides the preset (0 = the analytic ring path only, so no target at
        // all). RG16F: the wave equation carries the current and the previous step and nothing
        // else, and both are signed heights in METRES of surface displacement - 8 bits would
        // quantise the field into terraces after a few dozen steps.
        const u32 ripple_dim = (ps_r__water_ripple > 0) ? u32(ps_r__water_ripple) : 0u;
        if (ripple_dim)
        {
            // The state every reader binds, (height, velocity), and the two complex scratch
            // buffers the spectral solver ping-pongs through (da_ripple_fft.h). All three 32-bit:
            // an FFT in half precision is noise after a few hundred steps, and the readers filter
            // this format fine on feature level 11. The scratch pair is written by compute.
            rt_WaterRipple.create(r2_RT_water_ripple "0", ripple_dim, ripple_dim, gvk::FMT_G32R32F, 1, { CRT::CreateUAV });
            rt_WaterRippleFFT[0].create(r2_RT_water_ripple_fft "a", ripple_dim, ripple_dim, gvk::FMT_G32R32F, 1, { CRT::CreateUAV });
            rt_WaterRippleFFT[1].create(r2_RT_water_ripple_fft "b", ripple_dim, ripple_dim, gvk::FMT_G32R32F, 1, { CRT::CreateUAV });
            // A fresh target holds whatever the allocator left in it: one texel that decodes to
            // a NaN spreads over the whole field within a step of the solver. The sim primes
            // them as well; this covers the frames before it runs.
            RCache.ClearRT(rt_WaterRipple, {});
            RCache.ClearRT(rt_WaterRippleFFT[0], {});
            RCache.ClearRT(rt_WaterRippleFFT[1], {});
        }
        // What the CPU solves the ripple window against must be the size that was actually
        // created, not the one the preset currently wishes for: r__water_ripple is a live
        // console var and these targets are sized exactly once.
        ps_r__water_ripple_active = int(ripple_dim);

        // The visor's drop field. Off with the effect itself (r2_lenswater is the options
        // checkbox and the preset's own ladder) - a mask nobody is wearing must not cost a
        // pass. The target is the SCREEN's aspect at a lower resolution, so one texel is
        // square in screen space and a drop on the glass is round without the shader having to
        // divide anything by an aspect it would have to be told. RGBA16F: thickness in
        // millimetres and a velocity in millimetres a second, both signed and both wanted to
        // better than a percent - the field is integrated for minutes at a time.
        const u32 visor_w = (ps_r2_lenswater && ps_r__visor_drops > 0) ? u32(ps_r__visor_drops) : 0u;
        if (visor_w)
        {
            const u32 visor_h = std::max(8u, (visor_w * h + w / 2) / w) & ~3u;
            rt_VisorDrops.create(r2_RT_visor_drops "0", visor_w, visor_h, gvk::FMT_A16B16G16R16F, 1);
            rt_VisorDropsTmp.create(r2_RT_visor_drops "n", visor_w, visor_h, gvk::FMT_A16B16G16R16F, 1);
            RCache.ClearRT(rt_VisorDrops, {});
            RCache.ClearRT(rt_VisorDropsTmp, {});
            ps_r__visor_drops_active = int(visor_w);
        }
        else
            ps_r__visor_drops_active = 0;

        // select albedo & accum
        rt_Color.create(*frame_memory, FrameTarget::Color);
        rt_Accumulator.create(*frame_memory, FrameTarget::Accumulator);

        // generic RTs
        rt_Generic_0.create(*frame_memory, FrameTarget::Generic0);
        rt_Generic_1.create(*frame_memory, FrameTarget::Generic1);
        rt_Generic.create(*frame_memory, FrameTarget::Generic);
        // 3D PDA UI target is created LAZILY in BeforeWorldRender on first demand: a full
        // device-size RGBA8 (~14.7 MB at 1440p) that only 3D-PDA-capable installs ever
        // sample must not tax everyone else. Full device size on purpose - the UI canvas,
        // the scissors, the font-atlas pick and the glyph emitter are all pinned to
        // Device.dwWidth/dwHeight (see the pda-3d port plan).
        // The cloud deck field: 512 texels over a 6 km square is ~12 m per texel, which is
        // finer than any cloud edge the field produces. One megabyte.
        rt_cloud_map.create(r2_RT_cloud_map, 1024, 1024, gvk::FMT_A8R8G8B8, 1);
        // Same format as the base depth so CopyResource works; the passes after the G-buffer
        // read it to tell first-person pixels apart (da_first_person.h).
        rt_depth_copy.create(r2_RT_depth_copy, w, h, HW.Caps.fDepth, 1);
        rt_SunShaftsMask.create(*frame_memory, FrameTarget::SunShaftsMask);
        rt_SunShaftsMaskSmoothed.create(*frame_memory, FrameTarget::SunShaftsMaskSmoothed);
        rt_SunShaftsPass0.create(*frame_memory, FrameTarget::SunShaftsPass0);
        rt_smaa_edges.create(*frame_memory, FrameTarget::SmaaEdges);
        rt_smaa_blend.create(*frame_memory, FrameTarget::SmaaBlend);
        // The TAA's history pair, 16-bit: the resolve takes 0.06 of a new frame, and a history of ten bits rounds away
        // every correction under 8/1023, so it never converges back to the sharp frame once the camera stops.
        rt_taa_history.create(r2_RT_taa_history, w, h, gvk::FMT_A16B16G16R16, 1);
        rt_taa_resolve.create(r2_RT_taa_resolve, w, h, gvk::FMT_A16B16G16R16, 1);
        // The reactive mask at render size: the upscalers read it, and native TAA too (the pixels the
        // forward passes painted over the opaque scene take the current frame's weight).
        rt_Reactive.create(*frame_memory, FrameTarget::Reactive);
        // The upscale slot (da_upscaler.h): the upscaler's output.
        rt_Upscaled.create(*frame_memory, FrameTarget::Upscaled);
        // The frame combine_2 and the flares draw into for phase_pp where rt_Color cannot hold it: an upscaler's is of
        // the display's size, an HDR one goes above 1.
        rt_PostDisplay.create(*frame_memory, FrameTarget::PostDisplay);
        // The motion vectors: MRT 2 of the G-buffer on the frames that want them (see
        // phase_scene_begin), read by TAA, the upscalers and frame generation.
        rt_Velocity.create(r2_RT_velocity, w, h, gvk::FMT_G16R16F, 1);
        t_velocity.create(r2_RT_velocity);

        // The feature lanes' targets, which read the velocity target.
        da_vrs_targets_create(*this);
        da_rt_targets_create(*this);

        // The volumetric lights gather here.
        rt_Generic_2.create(*frame_memory, FrameTarget::Generic2);
    }

    // The stencil marker of the lights
    {
        CBlender_light_marker b_light_marker;
        s_light_marker.create(&b_light_marker, "r2" DELIMITER "light_marker");
    }

    // DIRECT (spot)
    {
        const u32 smapsize = options.smapsize;

        gvk::LegacyFormat depth_format = gvk::FMT_D24X8;
        gvk::LegacyFormat surf_format = gvk::FMT_R32F;

        Flags32 flags{};
        depth_format = options.smap_format;
        surf_format = gvk::FMT_R5G6B5;

        // TODO: OGL: Don't create a color buffer for the shadow map.

        // Create gvk::FMT_D24X8 depth-stencil surface if HW smap is not supported,
        // otherwise - create texture with specified HW_smap_FORMAT
        const auto num_slices = R__NUM_SUN_CASCADES;
        rt_smap_depth.create(r2_RT_smap_depth, smapsize, smapsize, depth_format, 1, num_slices, flags);
        // The lamp shadow cache's atlas, in the live map's format so a slot copies into it texel for texel: two
        // 4096 pages, a hundred and twenty-eight 512 faces, 128 MB.
        // Its shader ships with the content: an archive older than the binaries has none, and the lamps keep the
        // stock faces then.
        IReader* smap_cache_ps = open_shader("da_smap_cache.ps");
        if (smap_cache_ps)
        {
            rt_smap_cache.create(r2_RT_smap_cache, 8192, 4096, depth_format);
            CBlender_da_smap_cache b_smap_cache;
            s_smap_cache.create(&b_smap_cache, "r2" DELIMITER "da_smap_cache");
            FVF::TL quad[4];
            quad[0].set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
            quad[1].set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
            quad[2].set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
            quad[3].set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
            g_smap_cache_vb.Create(sizeof(quad));
            memcpy(g_smap_cache_vb.Map(), quad, sizeof(quad));
            g_smap_cache_vb.Unmap(true);
            g_smap_cache_quad.create(FVF::F_TL, g_smap_cache_vb, RImplementation.QuadIB);
        }
        // A new atlas holds nothing the lamps' slots name.
        da_smap_cache_reset();
        // The light volumes' buffer and shader are made again at the next draw.
        da_lv_reset();
        da_light_grid_reset();
        FS.r_close(smap_cache_ps);
        rt_smap_rain.create(r2_RT_smap_rain, options.rain_smapsize, options.rain_smapsize, depth_format);
        rt_smap_rain_static.create(r2_RT_smap_rain_static, options.rain_smapsize, options.rain_smapsize, depth_format);
        rt_smap_rain_cover.create(r2_RT_smap_rain_cover, options.rain_smapsize, options.rain_smapsize, depth_format);
        RImplementation.r_rain.forget();
        {
            constexpr u32 flash_smapsize = 1024;
            rt_smap_flash.create(r2_RT_smap_flash, flash_smapsize, flash_smapsize, depth_format);
            RImplementation.r_flash.forget();
            CBlender_da_flash b_flash;
            s_flash.create(&b_flash, "null");
        }
        // The sun's exact early-out (r4_rendertarget.h).
        {
            const u32 blocks = smapsize / 8;
            rt_gvk_sun_tile.create(gvk_RT_sun_tile, blocks, blocks, gvk::FMT_G32R32F);
            rt_gvk_sun_mm.create(gvk_RT_sun_mm, blocks, blocks * R__NUM_SUN_CASCADES, gvk::FMT_G32R32F);
            CBlender_gvk_sun b_gvk_sun;
            s_gvk_sun.create(&b_gvk_sun, "r2" DELIMITER "gvk_sun");
            m_gvk_sun_read = options.advancedpp && ps_r_sun_quality > 2;
        }

        // First-person self-shadow. The map is its own, tight one instead of a slot in the sun
        // cascades on purpose: the world already casts the actor's body and the item's world
        // model, so a HUD caster in a world cascade would drop a second pair of arms onto the
        // ground. Its own map shadows the HUD pixels and nothing else. Created regardless of
        // the preset - one small depth surface - so r__hud_shadow takes effect without a
        // renderer restart, exactly like the other preset-driven render switches.
        {
            // The pass ships its own shader. An installation that updated the binaries but
            // not the content archive has no such file, and compiling a missing shader is
            // fatal - so the feature simply does not come up there.
            IReader* hud_shadow_ps = open_shader("hud_shadow.ps");
            const bool hud_shadow_shader_exists = !!hud_shadow_ps;
            FS.r_close(hud_shadow_ps);

            if (hud_shadow_shader_exists)
            {
                constexpr u32 hud_smapsize = 1024;
                rt_smap_hud.create(r2_RT_smap_hud, hud_smapsize, hud_smapsize, depth_format);
                if (rt_smap_hud)
                {
                    CBlender_hud_shadow b_hud_shadow;
                    s_hud_shadow.create(&b_hud_shadow, "null");
                }
            }
        }

        // Accum mask
        {
            CBlender_accum_direct_mask b_accum_mask;
            s_accum_mask.create(&b_accum_mask, "r2" DELIMITER "accum_mask");
        }

        // The sunlit air (r4_rendertarget_phase_froxels.cpp).
        if (options.advancedpp)
            froxels_create();
        // The glossy surfaces' reflections without ray tracing (r4_rendertarget_phase_ssr.cpp).
        ssr_create();
    }

    // RAIN
    // TODO: Create resources only when the rain is enabled.
    // Or make the rain switch dynamic?
    {
        CBlender_rain b_rain;
        s_rain.create(&b_rain, "null");
    }

    // POINT (the volumes: the light volumes draw them, da_light_volumes.cpp)
    {
        accum_point_geom_create();
        g_accum_point.create(gvk::FVF_XYZ, g_accum_point_vb, g_accum_point_ib);
        accum_omnip_geom_create();
        g_accum_omnipart.create(gvk::FVF_XYZ, g_accum_omnip_vb, g_accum_omnip_ib);
    }

    // SPOT
    {
        accum_spot_geom_create();
        g_accum_spot.create(gvk::FVF_XYZ, g_accum_spot_vb, g_accum_spot_ib);
    }

    // REFLECTED
    {
        CBlender_accum_reflected b_accum_reflected;
        s_accum_reflected.create(&b_accum_reflected, "r2" DELIMITER "accum_refl");
    }

    // EXPOSURE, BLOOM
    {
        da_exposure_create();
        da_bloom_create();
        da_local_exposure_create();
        da_mblur_create();
    }

    da_save_picture_create();

    // AMBIENT OCCLUSION
    if (ps_r_ssao_mode != ssao_mode_off || da_rt_needs_ao_targets())
        ao_create();

    // COMBINE
    {
        static gvk::VertexElement dwDecl[] =
        {
            { 0, 0, gvk::DECLTYPE_FLOAT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0 }, // pos+uv
            gvk::DECL_END()
        };

        CBlender_combine b_combine;
        s_combine.create(&b_combine, "r2" DELIMITER "combine");
        CBlender_fxaa b_fxaa;
        s_fxaa.create(&b_fxaa, "r2" DELIMITER "fxaa");
        CBlender_smaa b_smaa;
        s_smaa.create(&b_smaa, "r2" DELIMITER "smaa");
        CBlender_taa b_taa;
        s_taa.create(&b_taa, "r2" DELIMITER "taa");
        g_fxaa.create(FVF::F_V, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);

        CBlender_sunshafts b_sunshafts;
        s_sunshafts.create(&b_sunshafts, "r2" DELIMITER "sunshafts");

        // The cloud deck field pass (phase_cloud_map): reads nothing from the frame.
        s_cloud_map.create("da_cloud_map");
        // The volumetric deck: marched at half resolution into clouds0, clouds1 keeps the
        // previous frame for the temporal blend; the composite lays it over the sky.
        rt_clouds[0].create(r2_RT_clouds0, Device.dwRenderWidth / 2, Device.dwRenderHeight / 2, gvk::FMT_A16B16G16R16F, 1);
        rt_clouds[1].create(r2_RT_clouds1, Device.dwRenderWidth / 2, Device.dwRenderHeight / 2, gvk::FMT_A16B16G16R16F, 1);
        s_clouds_march.create("da_clouds_march");
        s_clouds_composite.create("da_clouds");

        s_puddle_refl.create("da_puddle_refl");

        // The upscale slot's passes and combine_2 over the upscaler's output. The shaders ship with
        // the content: an install whose archive is older than the binaries has none, compiling a
        // missing file is fatal, and without them no upscaler starts (da_upscaler_create).
        // The reactive mask pass serves native TAA as well.
        {
            bool shaders_exist = true;
            for (pcstr shader : { "da_upscale_identity.ps", "da_depth_upscale.ps", "da_reactive.ps" })
            {
                IReader* file = open_shader(shader);
                shaders_exist = shaders_exist && file;
                FS.r_close(file);
            }
            if (shaders_exist)
            {
                CBlender_da_upscale b_upscale;
                s_upscale.create(&b_upscale, "r2" DELIMITER "da_upscale");
                if (da_upscaler_active())
                {
                    CBlender_combine b_combine_display{ r2_RT_upscaled };
                    s_combine_display.create(&b_combine_display, "r2" DELIMITER "combine");
                }
            }
        }
        s_combine_volumetric.create("combine_volumetric");
        g_combine_VP.create(dwDecl, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
        g_combine.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
        g_combine_2UV.create(FVF::F_TL2uv, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
        g_combine_cuboid.create(dwDecl, RImplementation.Vertex.Buffer(), RImplementation.Index.Buffer());

        constexpr u32 fvf_aa_blur = gvk::FVF_XYZRHW | gvk::FVF_TEX4 | gvk::FVF_TEXCOORDSIZE2(0) | gvk::FVF_TEXCOORDSIZE2(1) |
            gvk::FVF_TEXCOORDSIZE2(2) | gvk::FVF_TEXCOORDSIZE2(3);
        g_aa_blur.create(fvf_aa_blur, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);

        constexpr u32 fvf_aa_AA = gvk::FVF_XYZRHW | gvk::FVF_TEX7 | gvk::FVF_TEXCOORDSIZE2(0) | gvk::FVF_TEXCOORDSIZE2(1) |
            gvk::FVF_TEXCOORDSIZE2(2) | gvk::FVF_TEXCOORDSIZE2(3) | gvk::FVF_TEXCOORDSIZE2(4) | gvk::FVF_TEXCOORDSIZE4(5) |
            gvk::FVF_TEXCOORDSIZE4(6);
        g_aa_AA.create(fvf_aa_AA, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    }

    // Build textures
    build_textures();

    // PP
    s_postprocess.create("postprocess");
    g_postprocess.create(gvk::FVF_XYZRHW | gvk::FVF_DIFFUSE | gvk::FVF_SPECULAR | gvk::FVF_TEX3,
        RImplementation.Vertex.Buffer(), RImplementation.QuadIB);

    // Menu
    s_menu.create("distort");
    g_menu.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);

    // Their counterparts over the display-size targets (content scripts, so only when the archive carries them).
    if (rt_PostDisplay && RImplementation.Resources->_lua_HasShader("da_postprocess_display"))
        s_postprocess_display.create("da_postprocess_display");
    if (da_upscaler_active() && RImplementation.Resources->_lua_HasShader("da_menu_display"))
        s_menu_display.create("da_menu_display");

    if (rt_Output)
        s_output.create("da_output");

    //
    dwWidth[RCache.context_id] = Device.dwWidth;
    dwHeight[RCache.context_id] = Device.dwHeight;
}

CRenderTarget::~CRenderTarget()
{
    froxels_destroy();
    ssr_destroy();
    da_rt_targets_destroy(*this);
    da_vrs_targets_destroy(*this);
    for (auto& tex : cloud_readback)
        _RELEASE(tex);
    da_water_field_release();
    if (t_ao)
        t_ao->surface_set(nullptr);
    _RELEASE(m_ao_none);
    ps_r__water_ripple_active = 0;
    //
    accum_spot_geom_destroy();
    accum_omnip_geom_destroy();
    accum_point_geom_destroy();
    g_smap_cache_quad.destroy();
    if (g_smap_cache_vb)
        g_smap_cache_vb.Release();
}

void CRenderTarget::reset_light_marker(CBackend& cmd_list, bool bResetStencil)
{
    dwLightMarkerID = k_stencil_light;
    if (bResetStencil)
    {
        u32 Offset;
        float _w = float(Device.dwRenderWidth);
        float _h = float(Device.dwRenderHeight);
        u32 C = color_rgba(255, 255, 255, 255);
        float eps = 0;
        float _dw = 0.5f;
        float _dh = 0.5f;
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-_dw, _h - _dh, eps, 1.f, C, 0, 0);
        pv++;
        pv->set(-_dw, -_dh, eps, 1.f, C, 0, 0);
        pv++;
        pv->set(_w - _dw, _h - _dh, eps, 1.f, C, 0, 0);
        pv++;
        pv->set(_w - _dw, -_dh, eps, 1.f, C, 0, 0);
        pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);
        cmd_list.set_Element(s_light_marker->E[0]);
        cmd_list.set_Geometry(g_combine);
        cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}

void CRenderTarget::increment_light_marker(CBackend& cmd_list)
{
    dwLightMarkerID += 2;

    if (dwLightMarkerID > 255)
        reset_light_marker(cmd_list, true);
}

} // namespace xray::render
