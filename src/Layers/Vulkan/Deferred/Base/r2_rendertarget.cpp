#include "stdafx.h"
#include "xrEngine/Environment.h"
#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/blenders/blender_light_occq.h"
#include "Layers/Vulkan/Render/blenders/blender_light_mask.h"
#include "Layers/Vulkan/Render/blenders/blender_light_direct.h"
#include "Layers/Vulkan/Render/blenders/blender_light_point.h"
#include "Layers/Vulkan/Render/blenders/blender_light_spot.h"
#include "Layers/Vulkan/Render/blenders/blender_light_reflected.h"
#include "Layers/Vulkan/Render/blenders/blender_combine.h"
#include "Layers/Vulkan/Render/blenders/blender_bloom_build.h"
#include "Layers/Vulkan/Render/blenders/blender_smaa.h"
#include "Layers/Vulkan/Render/blenders/blender_luminance.h"
#include "Layers/Vulkan/Render/blenders/blender_ssao.h"

#include "Layers/Vulkan/Render/blenders/MSAABlender.h"
#include "Layers/Vulkan/Render/blenders/RainBlender.h"

#include "Layers/Vulkan/Render/blenders/MinMaxSMBlender.h"
#    include "Layers/Vulkan/Render/blenders/HDAOCSBlender.h"
#    include "Layers/Vulkan/Render/blenders/blender_hud_shadow.h"
#    include "Layers/Vulkan/Render/blenders/blender_gtao.h"
#    include "Layers/Vulkan/Render/blenders/blender_da_upscale.h"
#    include "Layers/Vulkan/Render/blenders/blender_da_smap_cache.h"
#    include "Layers/Vulkan/Deferred/da_smap_cache.h"
#    include "Layers/Vulkan/Deferred/da_light_volumes.h"
#    include "Layers/Vulkan/Deferred/da_upscaler.h"
#    include "Layers/Vulkan/Deferred/da_vrs.h"
#    include "Layers/Vulkan/Deferred/da_rt.h"
#    include "Layers/Vulkan/Deferred/da_async.h"

// Ripple-field resolution the preset picked (0 = the analytic ring path only): the target pair
// is created at that size, so a preset change takes effect on renderer restart like the rest of
// the create-time ladder. Defined in xr_ioc_cmd.cpp - both DLLs read it.
extern ENGINE_API int ps_r__water_ripple;
// The size the pair was ACTUALLY created at, 0 when none was. Everything that has to agree with
// the targets - the CPU's ripple window, the sim's own texel count - reads this one and not the
// wish above, which a live preset change moves out from under them.
extern ENGINE_API int ps_r__water_ripple_active;
// The visor's drop field, and the width it was actually created at. Same contract as the ripple
// pair above: the ladder is read once, here, and everything that has to agree with the target
// reads back what was made rather than what the console currently wishes for.
extern ENGINE_API int ps_r__visor_drops;
extern ENGINE_API int ps_r__visor_drops_active;
extern ECORE_API int ps_r2_lenswater;

namespace xray::render::RENDER_NAMESPACE
{
IReader* open_shader(pcstr shader);

// r4_water_field.cpp: the baked field is a plain texture, not a target, so its lifetime is
// managed there and only bracketed here.
extern void da_water_field_create_placeholder();
extern void da_water_field_release();

void CRenderTarget::u_stencil_optimize(CBackend& cmd_list, eStencilOptimizeMode eSOM)
{
    PIX_EVENT(stencil_optimize);

    // TODO: DX11: remove half pixel offset?
    VERIFY(RImplementation.o.nvstencil);
    u32 Offset;
    float _w = float(Device.dwRenderWidth);
    float _h = float(Device.dwRenderHeight);
    u32 C = color_rgba(255, 255, 255, 255);
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    float eps = 0;
    float _dw = 0.5f;
    float _dh = 0.5f;
    pv->set(-_dw, _h - _dh, eps, 1.f, C, 0, 0);
    pv++;
    pv->set(-_dw, -_dh, eps, 1.f, C, 0, 0);
    pv++;
    pv->set(_w - _dw, _h - _dh, eps, 1.f, C, 0, 0);
    pv++;
    pv->set(_w - _dw, -_dh, eps, 1.f, C, 0, 0);
    pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    cmd_list.set_Element(s_occq->E[1]);

    switch (eSOM)
    {
    case SO_Light: cmd_list.StateManager.SetStencilRef(dwLightMarkerID); break;
    case SO_Combine: cmd_list.StateManager.SetStencilRef(0x01); break;
    default: VERIFY(!"CRenderTarget::u_stencil_optimize. switch no default!");
    }

    cmd_list.set_Geometry(g_combine);
    cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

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

// 2D texgen for jitter (texture adjustment matrix)
void CRenderTarget::u_compute_texgen_jitter(CBackend& cmd_list, Fmatrix& m_Texgen_J)
{
    // place into 0..1 space
    Fmatrix m_TexelAdjust =
    {
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f
    };
    m_Texgen_J.mul(m_TexelAdjust, cmd_list.xforms.m_wvp);

    // rescale - tile it
    float scale_X = float(Device.dwRenderWidth) / float(TEX_jitter);
    float scale_Y = float(Device.dwRenderHeight) / float(TEX_jitter);
    m_TexelAdjust.scale(scale_X, scale_Y, 1.f);
    m_Texgen_J.mulA_44(m_TexelAdjust);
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

void manually_assign_texture(ref_shader& shader, pcstr textureName, pcstr rendertargetTextureName)
{
    SPass& pass = *shader->E[0]->passes[0];
    if (!pass.constants)
        return;

    const ref_constant constant = pass.constants->get(textureName);
    if (!constant)
        return;

    const auto index = constant->samp.index;
    pass.T->create_texture(index, rendertargetTextureName, false);
}

namespace
{
constexpr pcstr gvk_RT_sun_tile = "$user$gvk_sun_tile";
constexpr pcstr gvk_RT_sun_mm = "$user$gvk_sun_mm";

// The sun's accumulation with the exact early-out. Elements 0-2 are the stock near (and middle), near min-max and far
// accumulations of a single-sampled frame with the new cascades (CBlender_accum_direct), over accum_sun_all*.ps: the
// min/max blocks bound. 3 and 4 build the blocks.
class CBlender_gvk_sun final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the sun accumulation with the exact early-out"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }

    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);

        const auto lighting = [&C](bool is_far)
        {
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
            if (!is_far)
                C.PassSET_ZB(TRUE, FALSE, TRUE);
            C.r_dx11Texture("s_position", r2_RT_P);
            C.r_dx11Texture("s_normal", r2_RT_N);
            C.r_dx11Texture("s_diffuse", r2_RT_albedo);
            C.r_dx11Texture("s_material", r2_material);
            C.r_dx11Texture("s_accumulator", r2_RT_accum);
            C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
            C.r_dx11Texture("s_smap", r2_RT_smap_depth);
            C.r_dx11Texture("s_rt_sun", r2_RT_rt_sun);
            if (!is_far)
                C.r_dx11Texture("s_smap_minmax", r2_RT_smap_depth_minmax);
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
        case 0:
            C.r_Pass("accum_sun", "accum_sun_all", false, TRUE, FALSE, FALSE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO);
            lighting(false);
            break;
        case 1:
            C.r_Pass("accum_sun", "accum_sun_all_minmax", false, TRUE, FALSE, FALSE, gvk::LEGACY_BLEND_ONE,
                gvk::LEGACY_BLEND_ZERO);
            lighting(false);
            break;
        case 2:
            C.r_Pass("accum_sun", "accum_sun_all_far", false, TRUE, FALSE, FALSE, gvk::LEGACY_BLEND_ONE,
                gvk::LEGACY_BLEND_ZERO);
            lighting(true);
            break;
        case 3:
            C.r_Pass("da_fullscreen", "gvk_sun_minmax", FALSE, FALSE, FALSE);
            C.r_dx11Texture("s_smap", r2_RT_smap_depth);
            C.r_dx11Sampler("smp_nofilter");
            C.r_End();
            break;
        case 4:
            C.r_Pass("da_fullscreen", "gvk_sun_minmax_dilate", FALSE, FALSE, FALSE);
            C.r_dx11Texture("s_sun_tile", gvk_RT_sun_tile);
            C.r_End();
            break;
        }
    }
};

// The sun in two passes, a near or middle cascade's: its seam's discard alone
// (element 2, the stencil's mark), then its light without a discard (0, and 1 with the stock min-max map) under early
// depth and stencil tests. In one pass the discard held the tests back until the whole filter had run for every pixel
// the cascade's box covers on the screen, most of them another cascade's.
class CBlender_gvk_sun_split final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the sun accumulation, the seam apart"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }

    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        static constexpr pcstr k_pixel[] = {"accum_sun_all_light", "accum_sun_all_light_minmax", "accum_sun_all_seam"};
        if (C.iElement >= std::size(k_pixel))
            return;
        C.r_Pass("accum_sun", k_pixel[C.iElement], false, TRUE, FALSE, FALSE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO);
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.PassSET_ZB(TRUE, FALSE, TRUE);
        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo);
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_accumulator", r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_RT_cloud_map);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);
        C.r_dx11Texture("s_rt_sun", r2_RT_rt_sun);
        C.r_dx11Texture("s_smap_minmax", r2_RT_smap_depth_minmax);
        C.r_dx11Texture("s_sun_mm", gvk_RT_sun_mm);
        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        jitter(C);
        C.r_dx11Sampler("smp_smap");
        C.r_End();
    }
};
} // namespace

CRenderTarget::CRenderTarget()
{
    ZoneScoped;

    static constexpr pcstr SAMPLE_DEFS[] = { "0", "1", "2", "3", "4", "5", "6", "7" };

    if (!strstr(Core.Params, "-smap"))
        RImplementation.o.smapsize = ps_r2_smapsize;

    RImplementation.m_SMAPSize = RImplementation.o.smapsize;
    RImplementation.o.rain_smapsize = ps_r3_dyn_wet_surf_sm_res;

    const auto& options = RImplementation.o;

    const u32 SampleCount  = options.msaa ? options.msaa_samples : 1u;
    const u32 BoundSamples = options.msaa_opt ? 1u : options.msaa_samples;

#ifdef DEBUG
    Msg("MSAA samples = %d", SampleCount);
    if (options.msaa_opt)
        Msg("MSAA_opt = on");
    if (options.gbuffer_opt)
        Msg("gbuffer_opt = on");
#endif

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
    RImplementation.Resources->Evict();

    // Blenders

    if (options.msaa)
    {
        for (u32 i = 0; i < BoundSamples; ++i)
        {
            b_accum_volumetric_msaa[i] = xr_new<CBlender_accum_volumetric_msaa>("ISAMPLE", SAMPLE_DEFS[i]);
        }
    }

    // NORMAL
    {
        // The upscaler (r__fsr / r__dlss) decides the render size first: every scene target below
        // is that size, the back buffer, the base depth and the targets after the upscale are the
        // display size. Without an upscaler both are the display size.
        da_update_render_size();
        const bool upscale = da_upscaler_active();
        const u32 dw = Device.dwWidth, dh = Device.dwHeight;
        u32 w = Device.dwRenderWidth, h = Device.dwRenderHeight;
        rt_Base.resize(HW.BackBufferCount);
        for (u32 i = 0; i < HW.BackBufferCount; i++)
        {
            string32 temp;
            xr_sprintf(temp, "%s%u", r2_RT_base, i);
            rt_Base[i].create(temp, dw, dh, HW.Caps.fTarget, 1, { CRT::CreateBase });
        }
        rt_Base_Depth.create(r2_RT_base_depth, dw, dh, HW.Caps.fDepth, 1, { CRT::CreateBase });

        // An upscaler reads the scene depth while the base depth is written from it, so the two are
        // separate targets then even at a 1:1 ratio.
        if (options.msaa)
            rt_MSAADepth.create(r2_RT_MSAAdepth, w, h, gvk::FMT_D24S8, SampleCount);
        else if (upscale)
            rt_MSAADepth.create(r2_RT_MSAAdepth, w, h, HW.Caps.fDepth, 1);
        else
            rt_MSAADepth = rt_Base_Depth;
        rt_Render_Depth = options.msaa ? rt_Base_Depth : rt_MSAADepth;

        rt_Position.create(r2_RT_P, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
        // Scene-grab target for water SSLR ("$user$ssr", bound to s_image by effects_water.s).
        // ALWAYS single-sampled: with MSAA off the lit frame is CopyResource'd into it, with
        // MSAA on it is ResolveSubresource'd - both require a non-MSAA destination.
        rt_SSR.create(r2_RT_SSR, w, h, gvk::FMT_A8R8G8B8, 1);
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
            rt_WaterRipple.create(r2_RT_water_ripple "0", ripple_dim, ripple_dim, gvk::FMT_G32R32F, 1);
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
        if (!options.gbuffer_opt)
            rt_Normal.create(r2_RT_N, w, h, gvk::FMT_A16B16G16R16F, SampleCount);

        // select albedo & accum
        if (options.mrtmixdepth)
        {
            // NV50
            rt_Color.create(r2_RT_albedo, w, h, gvk::FMT_A8R8G8B8, SampleCount);
            rt_Accumulator.create(r2_RT_accum, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
        }
        else
        {
            // can't - mix-depth
            if (options.fp16_blend)
            {
                // NV40
                if (!options.gbuffer_opt)
                {
                    rt_Color.create(
                        r2_RT_albedo, w, h, gvk::FMT_A16B16G16R16F, SampleCount); // expand to full
                    rt_Accumulator.create(r2_RT_accum, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
                }
                else
                {
                    rt_Color.create(
                        r2_RT_albedo, w, h, gvk::FMT_A8R8G8B8, SampleCount); // expand to full
                    rt_Accumulator.create(r2_RT_accum, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
                }
            }
            else
            {
                // R4xx, no-fp-blend,-> albedo_wo
                VERIFY(options.albedo_wo);
                rt_Color.create(r2_RT_albedo, w, h, gvk::FMT_A8R8G8B8, SampleCount); // normal
                rt_Accumulator.create(r2_RT_accum, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
                rt_Accumulator_temp.create(r2_RT_accum_temp, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
            }
        }

        // generic(LDR) RTs
        rt_Generic_0.create(r2_RT_generic0, w, h, gvk::FMT_A8R8G8B8, 1);
        rt_Generic_1.create(r2_RT_generic1, w, h, gvk::FMT_A8R8G8B8, 1);
        rt_Generic.create(r2_RT_generic, w, h, gvk::FMT_A8R8G8B8, 1);
        // 3D PDA UI target is created LAZILY in BeforeWorldRender on first demand: a full
        // device-size RGBA8 (~14.7 MB at 1440p) that only 3D-PDA-capable installs ever
        // sample must not tax everyone else. Full device size on purpose - the UI canvas,
        // the scissors, the font-atlas pick and the glyph emitter are all pinned to
        // Device.dwWidth/dwHeight (see the pda-3d port plan).
        // The cloud deck field: 512 texels over a 6 km square is ~12 m per texel, which is
        // finer than any cloud edge the field produces. One megabyte.
        rt_cloud_map.create(r2_RT_cloud_map, 1024, 1024, gvk::FMT_A8R8G8B8, 1);
        // Same format as the base depth so CopyResource works; the light accumulation reads
        // it to tell first-person pixels apart (see da_hud_light.h).
        if (!options.msaa)
            rt_depth_copy.create(r2_RT_depth_copy, w, h, HW.Caps.fDepth, 1);
        rt_SunShaftsMask.create(r2_RT_SunShaftsMask, w, h, gvk::FMT_A8R8G8B8, 1);
        rt_SunShaftsMaskSmoothed.create(r2_RT_SunShaftsMaskSmoothed, w, h, gvk::FMT_A8R8G8B8, 1);
        rt_SunShaftsPass0.create(r2_RT_SunShaftsPass0, w, h, gvk::FMT_A8R8G8B8, 1);
        // SMAA working targets. RGBA8 like the donor's R2 flavour: edge mask lives in RG,
        // blend weights use all four channels. Always single-sampled - the pass reads and
        // writes the already-resolved LDR frame.
        rt_smaa_edges.create(r2_RT_smaa_edges, w, h, gvk::FMT_A8R8G8B8, 1);
        rt_smaa_blend.create(r2_RT_smaa_blend, w, h, gvk::FMT_A8R8G8B8, 1);
        // Camera-TAA history pair, 10-bit: with the 0.12 update gain of the resolve an 8-bit
        // history rounds away every correction under ~4/255 and never converges back to the
        // sharp frame once the camera stops. The resolve writes rt_taa_resolve as its second
        // target next to the RGBA8 frame and the copy into rt_taa_history is format-exact.
        // The pass reads the deferred position as a plain 2D surface, so not under MSAA.
        if (!RImplementation.o.msaa)
        {
            rt_taa_history.create(r2_RT_taa_history, w, h, gvk::FMT_A2B10G10R10, 1);
            rt_taa_resolve.create(r2_RT_taa_resolve, w, h, gvk::FMT_A2B10G10R10, 1);
        }
        // The reactive mask at render size: the upscalers read it, and native TAA too (the pixels the
        // forward passes painted over the opaque scene take the current frame's weight).
        if (upscale || !RImplementation.o.msaa)
        {
            // Streamline's Vulkan side has no R8_UNORM among the formats it describes images by.
            rt_Reactive.create(r2_RT_reactive, w, h, gvk::FMT_R16F, 1);
        }
        // The upscale slot (da_upscaler.h): the upscaler's output, and the display-size frame combine_2
        // and the flares draw into for phase_pp.
        if (upscale)
        {
            rt_Upscaled.create(r2_RT_upscaled, dw, dh, gvk::FMT_A16B16G16R16F, 1, { CRT::CreateUAV });
            rt_PostDisplay.create(r2_RT_post_display, dw, dh, gvk::FMT_A8R8G8B8, 1);
        }
        // The motion vectors: MRT 2 of the packed G-buffer on the frames that want them (see
        // phase_scene_begin), read by TAA, the upscalers and frame generation. The unpacked
        // layout has no free slot and MSAA has no temporal filter, so neither gets one.
        if (!options.msaa && options.gbuffer_opt)
            rt_Velocity.create(r2_RT_velocity, w, h, gvk::FMT_G16R16F, 1);
        t_velocity.create(r2_RT_velocity);

        // The DirectX 12 features' targets, which read the velocity target.
        da_vrs_targets_create(*this);
        da_rt_targets_create(*this);

        if (!options.msaa)
        {
            rt_Generic_0_r = rt_Generic_0;
            rt_Generic_1_r = rt_Generic_1;
        }
        else
        {
            rt_Generic_0_r.create(r2_RT_generic0_r, w, h, gvk::FMT_A8R8G8B8, SampleCount);
            rt_Generic_1_r.create(r2_RT_generic1_r, w, h, gvk::FMT_A8R8G8B8, SampleCount);
        }
        //	Igor: for volumetric lights
        // rt_Generic_2.create			(r2_RT_generic2,w,h,gvk::FMT_A8R8G8B8		);
        //	temp: for higher quality blends
        if (options.advancedpp)
            rt_Generic_2.create(r2_RT_generic2, w, h, gvk::FMT_A16B16G16R16F, SampleCount);
    }

    // OCCLUSION
    {
        CBlender_light_occq b_occq;
        s_occq.create(&b_occq, "r2" DELIMITER "occq");
    }

    // DIRECT (spot)
    pcstr smapTarget = r2_RT_smap_depth;
    {
        const u32 smapsize = options.smapsize;

        gvk::LegacyFormat depth_format = gvk::FMT_D24X8;
        gvk::LegacyFormat surf_format = gvk::FMT_R32F;

        Flags32 flags{};
        if (!options.HW_smap)
        {
            flags.flags = CRT::CreateSurface;
            smapTarget = r2_RT_smap_surf;
        }
        else
        {
            depth_format = (gvk::LegacyFormat)options.HW_smap_FORMAT;
            if (options.nullrt) // use nullrt if possible
                surf_format = (gvk::LegacyFormat)gvk::FourCC('N', 'U', 'L', 'L');
            else
                surf_format = gvk::FMT_R5G6B5;
        }

        // We only need to create rt_smap_surf on DX9, on DX10+ it's always a NULL render target
        // TODO: OGL: Don't create a color buffer for the shadow map.

        // Create gvk::FMT_D24X8 depth-stencil surface if HW smap is not supported,
        // otherwise - create texture with specified HW_smap_FORMAT
        const auto num_slices = RImplementation.o.support_rt_arrays ? R__NUM_SUN_CASCADES : 1;
        rt_smap_depth.create(r2_RT_smap_depth, smapsize, smapsize, depth_format, 1, num_slices, flags);
        // The lamp shadow cache's atlas, in the live map's format so a slot copies into it texel for texel: two
        // 4096 pages, a hundred and twenty-eight 512 faces, 128 MB.
        // Its shader ships with the content: an archive older than the binaries has none, and the lamps keep the
        // stock faces then.
        IReader* smap_cache_ps = open_shader("da_smap_cache.ps");
        if (options.HW_smap && smap_cache_ps)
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
            CopyMemory(g_smap_cache_vb.Map(), quad, sizeof(quad));
            g_smap_cache_vb.Unmap(true);
            g_smap_cache_quad.create(FVF::F_TL, g_smap_cache_vb, RImplementation.QuadIB);
        }
        // A new atlas holds nothing the lamps' slots name.
        da_smap_cache_reset();
        // The light volumes' buffer and shader are made again at the next draw.
        da_lv_reset();
        // The decals' G-buffer pass ships its shader with the content as well.
        IReader* wmark_ps = open_shader("da_wmark_gbuf.ps");
        m_wmark_gbuf_ok = wmark_ps != nullptr;
        FS.r_close(wmark_ps);
        FS.r_close(smap_cache_ps);
        rt_smap_rain.create(r2_RT_smap_rain, options.rain_smapsize, options.rain_smapsize, depth_format);
        if (options.minmax_sm)
        {
            rt_smap_depth_minmax.create(r2_RT_smap_depth_minmax, smapsize / 4, smapsize / 4, gvk::FMT_R32F);
            CBlender_createminmax b_create_minmax;
            s_create_minmax_sm.create(&b_create_minmax, "null");
        }
        // The sun's exact early-out (r4_rendertarget.h): only for the single-sampled hardware maps of the new cascades.
        const bool gvk_sun = options.HW_smap && options.support_rt_arrays && !options.msaa && !options.sunfilter &&
            !options.oldshadowcascades;
        if (gvk_sun)
        {
            const u32 blocks = smapsize / 8;
            rt_gvk_sun_tile.create(gvk_RT_sun_tile, blocks, blocks, gvk::FMT_G32R32F);
            rt_gvk_sun_mm.create(gvk_RT_sun_mm, blocks, blocks * R__NUM_SUN_CASCADES, gvk::FMT_G32R32F);
            CBlender_gvk_sun b_gvk_sun;
            s_gvk_sun.create(&b_gvk_sun, "r2" DELIMITER "gvk_sun");
            m_gvk_sun_read = options.advancedpp && ps_r_sun_quality > 2;
            CBlender_gvk_sun_split b_gvk_sun_split;
            s_gvk_sun_split.create(&b_gvk_sun_split, "r2" DELIMITER "gvk_sun_split");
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
            // fatal - so the feature simply does not come up there, the same way the HDAO
            // compute path checks for its own sources.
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

        // Accum direct
        {
            CBlender_accum_direct b_accum_direct;
            s_accum_direct.create(&b_accum_direct, "r2" DELIMITER "accum_direct");
        }

        // Accum direct/mask MSAA
        if (options.msaa)
        {
            for (u32 i = 0; i < BoundSamples; ++i)
            {
                CBlender_accum_direct_msaa b_accum_direct_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                s_accum_direct_msaa[i].create(&b_accum_direct_msaa, "r2" DELIMITER "accum_direct");
                CBlender_accum_direct_mask_msaa b_accum_mask_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                s_accum_mask_msaa[i].create(&b_accum_mask_msaa, "r2" DELIMITER "accum_direct");
            }
        }

        // The sunlit air (r4_rendertarget_phase_froxels.cpp).
        if (options.advancedpp)
            froxels_create();
        // The glossy surfaces' reflections without ray tracing (r4_rendertarget_phase_ssr.cpp).
        ssr_create();
    }

    // RAIN
    // TODO: DX11: Create resources only when DX11 rain is enabled.
    // Or make DX11 rain switch dynamic?
    {
        CBlender_rain b_rain;
        s_rain.create(&b_rain, "null");

        if (options.msaa)
        {
            for (u32 i = 0; i < BoundSamples; ++i)
            {
                CBlender_combine_msaa b_combine_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                s_combine_msaa[i].create(&b_combine_msaa, "r2" DELIMITER "combine");

                CBlender_rain_msaa b_rain_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                s_rain_msaa[i].create(&b_rain_msaa, "null");


                // CBlender_accum_direct_volumetric_msaa b_accum_direct_volumetric_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                // s_accum_volume_msaa[i].create(&b_accum_direct_volumetric_msaa, "lights" DELIMITER "lights_spot01");
                s_accum_volume_msaa[i].create(b_accum_volumetric_msaa[i], "lights" DELIMITER "lights_spot01");
            }
        }
    }

    if (options.msaa)
    {
        CBlender_msaa b_msaa;
        s_mark_msaa_edges.create(&b_msaa, "null");
    }

    // POINT (the volumes: the light volumes draw them on DirectX 11, 12 and Vulkan, da_light_volumes.cpp)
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

    // SPOT VOLUMETRIC
    if (options.advancedpp)
    {
        s_accum_volume.create("accum_volumetric", "lights" DELIMITER "lights_spot01");
        manually_assign_texture(s_accum_volume, "s_smap", smapTarget);
        s_accum_volume_unshadowed.create("accum_volumetric_unshadowed", "lights" DELIMITER "lights_spot01");
        accum_volumetric_geom_create();
        g_accum_volumetric.create(gvk::FVF_XYZ, g_accum_volumetric_vb, g_accum_volumetric_ib);
    }

    // REFLECTED
    {
        CBlender_accum_reflected b_accum_reflected;
        s_accum_reflected.create(&b_accum_reflected, "r2" DELIMITER "accum_refl");
        if (options.msaa)
        {
            for (u32 i = 0; i < BoundSamples; ++i)
            {
                CBlender_accum_reflected_msaa b_accum_reflected_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                s_accum_reflected_msaa[i].create(&b_accum_reflected_msaa, "null");
            }
        }
    }

    // BLOOM
    {
        gvk::LegacyFormat fmt = gvk::FMT_A8R8G8B8; // gvk::FMT_X8R8G8B8;
        u32 w = BLOOM_size_X, h = BLOOM_size_Y;
        constexpr u32 fvf_build = gvk::FVF_XYZRHW | gvk::FVF_TEX4 | gvk::FVF_TEXCOORDSIZE2(0) | gvk::FVF_TEXCOORDSIZE2(1) |
            gvk::FVF_TEXCOORDSIZE2(2) | gvk::FVF_TEXCOORDSIZE2(3);
        constexpr u32 fvf_filter = (u32)gvk::FVF_XYZRHW | gvk::FVF_TEX8 | gvk::FVF_TEXCOORDSIZE4(0) | gvk::FVF_TEXCOORDSIZE4(1) |
            gvk::FVF_TEXCOORDSIZE4(2) | gvk::FVF_TEXCOORDSIZE4(3) | gvk::FVF_TEXCOORDSIZE4(4) | gvk::FVF_TEXCOORDSIZE4(5) |
            gvk::FVF_TEXCOORDSIZE4(6) | gvk::FVF_TEXCOORDSIZE4(7);
        rt_Bloom_1.create(r2_RT_bloom1, w, h, fmt);
        rt_Bloom_2.create(r2_RT_bloom2, w, h, fmt);
        g_bloom_build.create(fvf_build, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
        g_bloom_filter.create(fvf_filter, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
        s_bloom_dbg_1.create("effects" DELIMITER "screen_set", r2_RT_bloom1);
        s_bloom_dbg_2.create("effects" DELIMITER "screen_set", r2_RT_bloom2);

        CBlender_bloom_build b_bloom;
        s_bloom.create(&b_bloom, "r2" DELIMITER "bloom");
        if (!options.msaa)
            s_bloom_msaa = s_bloom;
        else
        {
            CBlender_bloom_build_msaa b_bloom_msaa;
            s_bloom_msaa.create(&b_bloom_msaa, "r2" DELIMITER "bloom");
        }
        f_bloom_factor = 0.5f;
        da_bloom_create();
        da_mblur_create();
    }

    // Check if SSAO Ultra is allowed
    if (ps_r_ssao_mode != ssao_mode_hdao || !options.ssao_ultra)
        ps_r_ssao = _min(ps_r_ssao, 3);

    // HBAO
    if (options.ssao_opt_data)
    {
        u32 w = 0;
        u32 h = 0;
        if (options.ssao_half_data)
        {
            w = Device.dwRenderWidth / 2;
            h = Device.dwRenderHeight / 2;
        }
        else
        {
            w = Device.dwRenderWidth;
            h = Device.dwRenderHeight;
        }

        gvk::LegacyFormat fmt = HW.Caps.id_vendor == 0x10DE ? gvk::FMT_R32F : gvk::FMT_R16F;
        rt_half_depth.create(r2_RT_half_depth, w, h, fmt);

        CBlender_SSAO_noMSAA b_ssao;
        s_ssao.create(&b_ssao, "r2" DELIMITER "ssao");
    }

    // GTAO's targets (below); ray traced AO writes into the same ones.
    const bool gtao_targets = (ps_r_ssao_mode == ssao_mode_gtao || da_rt_needs_ao_targets()) && !RImplementation.o.msaa;
    // The async GTAO filter writes the final AO through a UAV: R16F with one, made before the blur
    // branch below could make the target G16R16F without it.
    if (gtao_targets)
        rt_ssao_temp.create(r2_RT_ssao_temp, Device.dwRenderWidth, Device.dwRenderHeight, gvk::FMT_R16F, 1, { CRT::CreateUAV });

    // HDAO/SSAO
    const bool ssao_blur_on = options.ssao_blur_on;
    const bool ssao_hdao_ultra = options.ssao_hdao && options.ssao_ultra && ps_r_ssao > 3;

    if (ssao_blur_on || ssao_hdao_ultra)
    {
        const u32 w = Device.dwRenderWidth, h = Device.dwRenderHeight;

        if (ssao_hdao_ultra)
        {
            if (options.msaa)
            {
                CBlender_CS_HDAO_MSAA b_hdao_msaa_cs;
                s_hdao_cs.create(&b_hdao_msaa_cs, "r2" DELIMITER "ssao");
            }
            else
            {
                CBlender_CS_HDAO b_hdao_cs;
                s_hdao_cs.create(&b_hdao_cs, "r2" DELIMITER "ssao");
            }
            rt_ssao_temp.create(r2_RT_ssao_temp, w, h, gvk::FMT_R16F, 1, { CRT::CreateUAV });
        }
        else if (ssao_blur_on)
        {
            CBlender_SSAO_noMSAA b_ssao;
            s_ssao.create(&b_ssao, "r2" DELIMITER "ssao");

            // Should be used in r*_rendertarget_phase_ssao.cpp but it's commented there.
            /*if (options.msaa)
            {
                for (u32 i = 0; i < BoundSamples; ++i)
                {
                    CBlender_SSAO_MSAA b_ssao_msaa{ "ISAMPLE", SAMPLE_DEFS[i] };
                    s_ssao_msaa[i].create(&b_ssao_msaa, "null");
                }
            }*/
            rt_ssao_temp.create(r2_RT_ssao_temp, w, h, gvk::FMT_G16R16F, SampleCount);
        }
    }

    // GTAO (ported from IX-Ray): full-res raw pass into rt_gtao, then a guided 8x8
    // filter into rt_ssao_temp, which combine_1 samples as s_occ. Needs SM5 gathers and
    // a single-sampled G-buffer, so it is not created under MSAA - combine_1 then keeps
    // its inline SSAO (USE_GTAO is gated the same way in r4_shaders.cpp).
    if (gtao_targets)
    {
        const u32 gw = Device.dwRenderWidth, gh = Device.dwRenderHeight;

        // x = linear view-z (the filter guide), y = raw AO. The donor packed the same
        // two halves into R32_UINT; our RT system has no uint formats and G16R16F
        // stores identical values. DirectX 12 adds the UAV of the async render pass.
        rt_gtao.create(r2_RT_gtao, gw, gh, gvk::FMT_G16R16F, 1, { CRT::CreateUAV });

        // The blur path did not run, so the final-AO target may not exist yet.
        if (!rt_ssao_temp)
            rt_ssao_temp.create(r2_RT_ssao_temp, gw, gh, gvk::FMT_R16F);
        // The filter's output and the temporal pass's history (gtao_temporal.ps).
        rt_gtao_cur.create(r2_RT_gtao_cur, gw, gh, gvk::FMT_R16F, 1, { CRT::CreateUAV });
        rt_gtao_hist[0].create(r2_RT_gtao_hist0, gw, gh, gvk::FMT_G16R16F);
        rt_gtao_hist[1].create(r2_RT_gtao_hist1, gw, gh, gvk::FMT_G16R16F);

        CBlender_gtao b_gtao;
        s_gtao.create(&b_gtao, "r2" DELIMITER "gtao");
        // The same two passes as compute shaders, for the async path.
        if (da_async_shader_exists("gtao_render.cs") && da_async_shader_exists("gtao_filter.cs"))
        {
            CBlender_gtao b_gtao_cs;
            b_gtao_cs.compute = true;
            s_gtao_cs.create(&b_gtao_cs, "r2" DELIMITER "gtao_cs");
        }
    }

    // TONEMAP
    {
        rt_LUM_64.create(r2_RT_luminance_t64, 64, 64, gvk::FMT_A16B16G16R16F);
        rt_LUM_8.create(r2_RT_luminance_t8, 8, 8, gvk::FMT_A16B16G16R16F);

        CBlender_luminance b_luminance;
        s_luminance.create(&b_luminance, "r2" DELIMITER "luminance");
        f_luminance_adapt = 0.5f;

        t_LUM_src.create(r2_RT_luminance_src);
        t_LUM_dest.create(r2_RT_luminance_cur);

        // create pool
        for (u32 it = 0; it < HW.Caps.iGPUNum * 2; it++)
        {
            string256 name;
            xr_sprintf(name, "%s_%d", r2_RT_luminance_pool, it);
            rt_LUM_pool[it].create(name, 1, 1, gvk::FMT_R32F);
            RCache.ClearRT(rt_LUM_pool[it], 0x7f7f7f7f);
        }
        u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), 0, 0, get_base_zb());
    }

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
        if (!RImplementation.o.msaa)
        {
            CBlender_taa b_taa;
            s_taa.create(&b_taa, "r2" DELIMITER "taa");
        }
        g_fxaa.create(FVF::F_V, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);

        CBlender_sunshafts b_sunshafts;
        s_sunshafts.create(&b_sunshafts, "r2" DELIMITER "sunshafts");

        // The cloud deck field pass (phase_cloud_map): reads nothing from the frame, so it is
        // fine under MSAA too.
        s_cloud_map.create("da_cloud_map");
        // The volumetric deck: marched at half resolution into clouds0, clouds1 keeps the
        // previous frame for the temporal blend; the composite lays it over the sky.
        rt_clouds[0].create(r2_RT_clouds0, Device.dwRenderWidth / 2, Device.dwRenderHeight / 2, gvk::FMT_A16B16G16R16F, 1);
        rt_clouds[1].create(r2_RT_clouds1, Device.dwRenderWidth / 2, Device.dwRenderHeight / 2, gvk::FMT_A16B16G16R16F, 1);
        s_clouds_march.create("da_clouds_march");
        s_clouds_composite.create("da_clouds");

        // Puddle reflections read the single-sampled G-buffer helpers; under MSAA common.h
        // types s_position as Texture2DMS and the shader would only fail to compile.
        if (!RImplementation.o.msaa)
            s_puddle_refl.create("da_puddle_refl");

        // The upscale slot's passes and combine_2 over the upscaler's output. The shaders ship with
        // the content: an install whose archive is older than the binaries has none, compiling a
        // missing file is fatal, and without them no upscaler starts (da_upscaler_create).
        // The reactive mask pass serves native TAA as well (single-sampled only).
        if (da_upscaler_active() || !RImplementation.o.msaa)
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
        s_combine_dbg_0.create("effects" DELIMITER "screen_set", r2_RT_smap_surf);
        s_combine_dbg_1.create("effects" DELIMITER "screen_set", r2_RT_luminance_t8);
        s_combine_dbg_Accumulator.create("effects" DELIMITER "screen_set", r2_RT_accum);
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
    if (!options.msaa)
        s_postprocess_msaa = s_postprocess;
    else
    {
        CBlender_postprocess_msaa b_postprocess_msaa;
        s_postprocess_msaa.create(&b_postprocess_msaa, "r2" DELIMITER "post");
    }

    // Menu
    s_menu.create("distort");
    g_menu.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);

    // Their counterparts over the display-size targets of the upscale slot (content scripts, so
    // only when the archive carries them).
    if (da_upscaler_active())
    {
        if (RImplementation.Resources->_lua_HasShader("da_postprocess_display"))
            s_postprocess_display.create("da_postprocess_display");
        if (RImplementation.Resources->_lua_HasShader("da_menu_display"))
            s_menu_display.create("da_menu_display");
    }

    // The async lane's state: the depth alias of the march's early-out, the compute shaders.
    da_async_targets_create(*this);

#if 0 // OpenGL: kept for historical reasons
    // Flip
    t_base = RImplementation.Resources->_CreateTexture(r2_base);
    t_base->surface_set(GL_TEXTURE_2D, get_base_rt());
    s_flip.create("effects" DELIMITER "screen_set", r2_base);
    g_flip.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
#endif

    //
    dwWidth[RCache.context_id] = Device.dwWidth;
    dwHeight[RCache.context_id] = Device.dwHeight;
}

CRenderTarget::~CRenderTarget()
{
    da_async_targets_destroy(*this);
    froxels_destroy();
    ssr_destroy();
    da_rt_targets_destroy(*this);
    da_vrs_targets_destroy(*this);
    for (auto& tex : cloud_readback)
        _RELEASE(tex);
    da_water_field_release();
    ps_r__water_ripple_active = 0;
    _RELEASE(t_ss_async);
    //
    accum_spot_geom_destroy();
    accum_omnip_geom_destroy();
    accum_point_geom_destroy();
    accum_volumetric_geom_destroy();
    g_smap_cache_quad.destroy();
    if (g_smap_cache_vb)
        g_smap_cache_vb.Release();

    // Blenders
    if (RImplementation.o.msaa)
    {
        const u32 bound = RImplementation.o.msaa_opt ? 1 : RImplementation.o.msaa_samples;

        for (u32 i = 0; i < bound; ++i)
        {
            xr_delete(b_accum_volumetric_msaa[i]);
        }
    }
}

void CRenderTarget::reset_light_marker(CBackend& cmd_list, bool bResetStencil)
{
    dwLightMarkerID = 5;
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
        cmd_list.set_Element(s_occq->E[2]);
        cmd_list.set_Geometry(g_combine);
        cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}

void CRenderTarget::increment_light_marker(CBackend& cmd_list)
{
    dwLightMarkerID += 2;

    const u32 iMaxMarkerValue = RImplementation.o.msaa ? 127 : 255;

    if (dwLightMarkerID > iMaxMarkerValue)
        reset_light_marker(cmd_list, true);
}

bool CRenderTarget::need_to_render_sunshafts()
{
    if (!(RImplementation.o.advancedpp && ps_r_sun_shafts))
        return false;

    {
        const auto& env = g_pGamePersistent->Environment().CurrentEnv;
        // Under a full cover the pass is skipped altogether, not drawn at zero strength.
        const float fValue = env.m_fSunShaftsIntensity * g_pGamePersistent->Environment().cloud_sun_visibility;
        if (fValue < 0.0001)
            return false;
    }

    return true;
}

bool CRenderTarget::use_minmax_sm_this_frame()
{
    switch (RImplementation.o.minmax_sm)
    {
    case CRender::MMSM_ON: return true;
    case CRender::MMSM_AUTO: return need_to_render_sunshafts();
    case CRender::MMSM_AUTODETECT:
    {
        const auto& [width, height] = HW.GetSurfaceSize();
        u32 dwScreenArea = width * height;

        if (dwScreenArea >= RImplementation.o.minmax_sm_screenarea_threshold)
            return need_to_render_sunshafts();
        return false;
    }

    default: return false;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
