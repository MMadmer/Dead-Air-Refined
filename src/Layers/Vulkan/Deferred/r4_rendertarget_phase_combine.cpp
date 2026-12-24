#include "stdafx.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrEngine/NightVision.h"
#include "Layers/Vulkan/Render/dxEnvironmentRender.h"
#include "Layers/Vulkan/Render/SceneOutput.h"
#include "Layers/Vulkan/Render/xms_glows.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "da_vrs.h"
#include "da_rt.h"

#include <optional>

#define STENCIL_CULL 0

namespace xray::render
{
float hclip(float v, float dim) { return 2.f * v / dim - 1.f; }

void CRenderTarget::phase_fxaa()
{
    PIX_EVENT(phase_fxaa);

    const float width = static_cast<float>(Device.dwRenderWidth);
    const float height = static_cast<float>(Device.dwRenderHeight);
    const float du = ps_r1_pps_u;
    const float dv = ps_r1_pps_v;

    u_setrt(RCache, rt_Generic, nullptr, nullptr, rt_Render_Depth);

    u32 offset = 0;
    auto* vertex = static_cast<FVF::V*>(RImplementation.Vertex.Lock(4, g_fxaa->vb_stride, offset));
    vertex++->set(du, dv + height, 0.f, 0.f, 1.f);
    vertex++->set(du, dv, 0.f, 0.f, 0.f);
    vertex++->set(du + width, dv + height, 0.f, 1.f, 1.f);
    vertex->set(du + width, dv, 0.f, 1.f, 0.f);
    RImplementation.Vertex.Unlock(4, g_fxaa->vb_stride);

    RCache.set_Element(s_fxaa->E[0]);
    RCache.set_Geometry(g_fxaa);
    RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    rt_Generic_0->swap_surface(RCache, *rt_Generic);
}

void CRenderTarget::phase_sunshafts()
{
    PIX_EVENT(phase_sunshafts);

    struct v_aa
    {
        Fvector4 p;
        Fvector2 uv0;
        Fvector2 uv1;
        Fvector2 uv2;
        Fvector2 uv3;
        Fvector2 uv4;
        Fvector4 uv5;
        Fvector4 uv6;
    };

    const float width = static_cast<float>(Device.dwRenderWidth);
    const float height = static_cast<float>(Device.dwRenderHeight);
    const float inverseWidth = 1.f / width;
    const float inverseHeight = 1.f / height;
    const Fvector2 p0 = { .5f * inverseWidth, .5f * inverseHeight };
    const Fvector2 p1 = { (width + .5f) * inverseWidth, (height + .5f) * inverseHeight };

    const auto renderPass = [&](const ref_rt& target, ref_selement element, ConstantName constant = {},
                                float x = 0.f, float y = 0.f, float z = 0.f)
    {
        u_setrt(RCache, target, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        u32 offset = 0;
        auto* vertex = static_cast<v_aa*>(RImplementation.Vertex.Lock(4, g_aa_AA->vb_stride, offset));
        vertex->p.set(EPS, height + EPS, EPS, 1.f);
        vertex->uv0.set(p0.x, p1.y);
        vertex->uv1.set(p0.x - inverseWidth, p1.y - inverseHeight);
        vertex->uv2.set(p0.x + inverseWidth, p1.y + inverseHeight);
        vertex->uv3.set(p0.x + inverseWidth, p1.y - inverseHeight);
        vertex->uv4.set(p0.x - inverseWidth, p1.y + inverseHeight);
        vertex->uv5.set(p0.x - inverseWidth, p1.y, p1.y, p0.x + inverseWidth);
        vertex->uv6.set(p0.x, p1.y - inverseHeight, p1.y + inverseHeight, p0.x);
        ++vertex;
        vertex->p.set(EPS, EPS, EPS, 1.f);
        vertex->uv0.set(p0.x, p0.y);
        vertex->uv1.set(p0.x - inverseWidth, p0.y - inverseHeight);
        vertex->uv2.set(p0.x + inverseWidth, p0.y + inverseHeight);
        vertex->uv3.set(p0.x + inverseWidth, p0.y - inverseHeight);
        vertex->uv4.set(p0.x - inverseWidth, p0.y + inverseHeight);
        vertex->uv5.set(p0.x - inverseWidth, p0.y, p0.y, p0.x + inverseWidth);
        vertex->uv6.set(p0.x, p0.y - inverseHeight, p0.y + inverseHeight, p0.x);
        ++vertex;
        vertex->p.set(width + EPS, height + EPS, EPS, 1.f);
        vertex->uv0.set(p1.x, p1.y);
        vertex->uv1.set(p1.x - inverseWidth, p1.y - inverseHeight);
        vertex->uv2.set(p1.x + inverseWidth, p1.y + inverseHeight);
        vertex->uv3.set(p1.x + inverseWidth, p1.y - inverseHeight);
        vertex->uv4.set(p1.x - inverseWidth, p1.y + inverseHeight);
        vertex->uv5.set(p1.x - inverseWidth, p1.y, p1.y, p1.x + inverseWidth);
        vertex->uv6.set(p1.x, p1.y - inverseHeight, p1.y + inverseHeight, p1.x);
        ++vertex;
        vertex->p.set(width + EPS, EPS, EPS, 1.f);
        vertex->uv0.set(p1.x, p0.y);
        vertex->uv1.set(p1.x - inverseWidth, p0.y - inverseHeight);
        vertex->uv2.set(p1.x + inverseWidth, p0.y + inverseHeight);
        vertex->uv3.set(p1.x + inverseWidth, p0.y - inverseHeight);
        vertex->uv4.set(p1.x - inverseWidth, p0.y + inverseHeight);
        vertex->uv5.set(p1.x - inverseWidth, p0.y, p0.y, p1.x + inverseWidth);
        vertex->uv6.set(p1.x, p0.y - inverseHeight, p0.y + inverseHeight, p1.x);
        RImplementation.Vertex.Unlock(4, g_aa_AA->vb_stride);

        RCache.set_Element(element);
        if (constant)
            RCache.set_c(constant, x, y, z, 0.f);
        RCache.set_Geometry(g_aa_AA);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    };

    {
        // The mask and its blurs; the last pass mixes the scene and keeps full rate.
        da_vrs_scope vrs(RCache, VrsPass::SunshaftsBlur);
        renderPass(rt_SunShaftsMask, s_sunshafts->E[0]);
        renderPass(rt_SunShaftsMaskSmoothed, s_sunshafts->E[1]);
        // z = 1: the first pass reads the sky mask and weighs the shafts by how much of the sun's disk it sees.
        renderPass(rt_SunShaftsPass0, s_sunshafts->E[2], "SSParams", ps_r2_sss_phase1, ps_r2_sss_radius, 1.f);
        renderPass(rt_SunShaftsMaskSmoothed, s_sunshafts->E[3], "SSParams", ps_r2_sss_phase2, ps_r2_sss_radius);
    }
    renderPass(rt_Generic, s_sunshafts->E[4], "SSParamsDISPLAY", ps_r2_sss_intensity, ps_r2_sss_blend);
    rt_Generic_0->swap_surface(RCache, *rt_Generic);
}

void CRenderTarget::phase_combine()
{
    PIX_EVENT(phase_combine);

    //	TODO: Remove half pixel offset
    u32 Offset = 0;
    Fvector2 p0, p1;

    //*** exposure-pipeline
    {
        t_LUM_src->surface_set(rt_LUM_pool[0]->pSurface);
        t_LUM_dest->surface_set(rt_LUM_pool[1]->pSurface);
    }

    // The ambient occlusion: ray traced, else the screen's, else none.
    GpuTimers.Begin(CGpuTimers::CombineAO);
    bool occlusion = da_rt_ao_pass(RCache);
    if (!occlusion && ps_r_ssao_mode != ssao_mode_off)
    {
        ao_create();
        phase_gtao(RCache);
        phase_gtao_temporal(RCache);
        occlusion = true;
    }
    t_ao->surface_set(occlusion ? static_cast<gvk::Resource*>(rt_ssao_temp->pSurface) : m_ao_none);
    GpuTimers.End(CGpuTimers::CombineAO);

    // The ray traced light of the surroundings, which combine_1 reads in place of the sky's cube times the hemisphere.
    da_rt_gi_pass(RCache);
    // The glossy surfaces' ray traced reflections, which combine_1 reads in place of the sky's cube.
    da_rt_gloss_pass(RCache);
    // Without them, what the screen shows of the world (r4_rendertarget_phase_ssr.cpp).
    phase_ssr(RCache);

    // The scene and, as the third target, the linear colour the next frame's glossy reflections reuse. The second one is
    // not bound: a mod's combine_1.ps may write the original's high there.
    {
        CGpuTimerScope gpu_clear(CGpuTimers::CombineClear);
        static const ref_rt none;
        // One copy of the frame, read next frame: the traced glossy reflections', else the screen-space reflections'.
        const ref_rt* gloss_scene = da_rt_gloss_scene_target();
        if (!gloss_scene)
            gloss_scene = ssr_scene_target();
        u_setrt(RCache, rt_Generic_0, none, gloss_scene ? *gloss_scene : none, rt_Render_Depth);
        // The alpha is the share of the sky in a pixel (da_scene_measured, da_tone.h): the sky and its clouds leave it,
        // combine_1 multiplies it by what its fog lets through.
        RCache.ClearRT(rt_Generic_0, {0.f, 0.f, 0.f, 1.f});
        if (gloss_scene)
            RCache.ClearRT((*gloss_scene)->pRT, {});
    }
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // From the sky to the volumetric light, what is drawn into the scene is linear light.
    std::optional<scene_output::Stage> linear_scene(std::in_place, RCache, rt_Generic_0->pRT);

    // draw skybox
    {
        CGpuTimerScope gpu_clouds(CGpuTimers::Clouds);
        g_pGamePersistent->Environment().RenderSky();

        // The deck: a full-screen pass over the sky pixels, in place of the stock cloud dome
        // (whose cap never reached the zenith). See r4_rendertarget_phase_clouds.cpp.
        phase_clouds_composite();

        //	Moved to shader!
        // RCache.set_Z(TRUE);
    }

    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1

    // This frame's view space to the previous frame's clip space: TAA's reprojection without motion vectors, and the
    // camera's motion for the motion blur.
    Fmatrix m_previous;
    {
        // (new-camera) -> (world) -> (old_viewproj)
        const bool historyValid = m_mblur_history_valid && m_mblur_frame + 1 == Device.dwFrame && !da_history_reset();
        if (historyValid)
            m_previous.mul(m_mblur_viewproj, Device.mInvView);
        else
            m_previous.set(Device.mProject);

        m_mblur_viewproj.set(Device.mFullTransform);
        m_mblur_frame = Device.dwFrame;
        m_mblur_history_valid = true;
    }

    // Draw full-screen quad textured with our scene image
    {
        PIX_EVENT(combine_1);
        CGpuTimerScope gpu_combine1(CGpuTimers::Combine1);
        // Compute params
        const env::WeatherFrame& weather = env::frame().weather;
        const float minamb = 0.001f;
        Fvector4 ambclr =
        {
            std::max(weather.ambient.x * 2.f, minamb),
            std::max(weather.ambient.y * 2.f, minamb),
            std::max(weather.ambient.z * 2.f, minamb),
            0
        };
        ambclr.mul(ps_r2_sun_lumscale_amb);

        Fvector4 envclr = weather.env_color;
        envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.z *= 2 * ps_r2_sun_lumscale_hemi;

        const Fvector fog = env::frame().FogColor();
        Fvector4 fogclr = {fog.x, fog.y, fog.z, 0};
        Fvector4 sunclr, sundir;

        // sun-params
        {
            light* fuckingsun = (light*)RImplementation.Lights.sun._get();
            Fvector L_dir, L_clr;
            float L_spec;
            L_clr.set(fuckingsun->color.r, fuckingsun->color.g, fuckingsun->color.b);
            L_spec = u_diffuse2s(L_clr);
            Device.mView.transform_dir(L_dir, fuckingsun->direction);
            L_dir.normalize();

            sunclr.set(L_clr.x, L_clr.y, L_clr.z, L_spec);
            sundir.set(L_dir.x, L_dir.y, L_dir.z, 0);
        }

        // Fill VB
        float scale_X = float(Device.dwRenderWidth) / float(TEX_jitter);
        float scale_Y = float(Device.dwRenderHeight) / float(TEX_jitter);

        // Fill vertex buffer
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
        pv++;
        pv->set(-1, -1, 0, 0, 0, 0, 0);
        pv++;
        pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
        pv++;
        pv->set(1, -1, 1, 0, 0, scale_X, 0);
        pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

        // Draw
        RCache.set_Element(s_combine->E[0]);
        // RCache.set_Geometry			(g_combine_VP		);
        RCache.set_Geometry(g_combine);

        RCache.set_c("m_v2w", RCache.xforms.get_inv_V());
        RCache.set_c("L_ambient", ambclr);

        RCache.set_c("Ldynamic_color", sunclr);
        RCache.set_c("Ldynamic_dir", sundir);

        RCache.set_c("env_color", envclr);
        RCache.set_c("fog_color", fogclr);

        RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    // The scene as combine_1 left it, in a copy a shader can read while the passes below draw into the scene: the water
    // refracts and mirrors it, the puddles and the traced reflections take what they show from it, the exposure is
    // measured from it, and the bloom and the reactive mask tell from it what the forward passes did to the scene.
    {
        PIX_EVENT(opaque_scene_grab);
        CGpuTimerScope gpu_grab(CGpuTimers::CombineGrab);
        // The layer will not copy from a bound target: park the output on another one first (bound again right after).
        u_setrt(RCache, rt_Generic_1, nullptr, nullptr, rt_Render_Depth);

        HW.get_context(CHW::IMM_CTX_ID)->CopyResource(rt_SSR->pSurface, rt_Generic_0->pSurface);
    }

    // Ray traced reflections, from the same frame copy, before anything reads them.
    da_rt_reflections_pass(RCache);

    // Puddle reflections - here and only here: the frame copy is taken (that is what gets
    // reflected) and water is not drawn yet (or puddles would reflect water that then gets
    // drawn over them).
    {
        da_vrs_scope vrs(RCache, VrsPass::PuddleRefl);
        CGpuTimerScope gpu_puddles(CGpuTimers::CombinePuddles);
        phase_da_puddle_refl();
    }

    // Forward rendering
    GpuTimers.Begin(CGpuTimers::CombineForward);
    {
        PIX_EVENT(Forward_rendering);
        u_setrt(RCache, rt_Generic_0, nullptr, nullptr, rt_Render_Depth);
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        //	TODO: CHeck this!
        // g_pGamePersistent->Environment().RenderClouds	();
        // The water's motion vectors are drawn after this pass, which consumes its draw lists.
        phase_water_velocity_collect();
        {
            da_vrs_scope vrs(RCache, VrsPass::Forward);
            RImplementation.render_forward();
        }
    }

    //	Igor: for volumetric lights
    //	combine light volume here
    if (m_bHasActiveVolumetric)
    {
        da_vrs_scope vrs(RCache, VrsPass::VolumetricCombine);
        CGpuTimerScope gpu_volumetric(CGpuTimers::FwdVolumetric);
        phase_combine_volumetric();
    }
    linear_scene.reset();
    GpuTimers.End(CGpuTimers::CombineForward);

    // The motion vectors the G-buffer does not carry: the sky, then the water surface over it.
    GpuTimers.Begin(CGpuTimers::CombineVelocity);
    phase_sky_velocity();
    phase_water_velocity();

    // Everything the motion vectors do not follow is on the scene by now (the forward passes and the volumetric light);
    // what follows is screen-space post. The upscaler and the native TAA weigh their history by the mask of it.
    const bool upscaling = da_upscaler_active();
    m_taa_reactive = !upscaling && ps_r__taa && s_taa && s_upscale && rt_Reactive;
    if (upscaling || m_taa_reactive)
        phase_reactive();
    GpuTimers.End(CGpuTimers::CombineVelocity);

    RCache.set_Stencil(FALSE);

    auto& dsgraph = RImplementation.get_imm_context();
    const bool distort = RImplementation.o.distortion_enabled && !(dsgraph.mapDistort.empty() && dsgraph.mapHUDDistort.empty());
    // The pass that ends the scene (blender_combine.cpp); over rt_Upscaled while an upscaler runs.
    ShaderElement& final_pass = *(upscaling ? s_combine_display : s_combine)
        ->E[(ps_r2_ls_flags.test(R2FLAG_AA) ? 1 : 2) + (distort ? 2 : 0)];

    GpuTimers.Begin(CGpuTimers::CombineBloom);
    // The engine's final pass reads the meter's picture under a distortion alone, a mod's may read it always.
    const ref_ctable& final_reads = final_pass.passes[0]->constants;
    phase_exposure(final_reads && final_reads->find("s_bloom"));
    phase_da_bloom();
    phase_da_local_exposure();
    GpuTimers.End(CGpuTimers::CombineBloom);

    // Distortion filter
    if (distort)
    {
        PIX_EVENT(render_distort_objects);
        CGpuTimerScope gpu_distort(CGpuTimers::CombineDistort);
        u_setrt(RCache, rt_Generic_1, nullptr, nullptr, rt_Render_Depth); // Now RT is a distortion mask
        RCache.ClearRT(rt_Generic_1, color_rgba(127, 127, 0, 127));
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        dsgraph.render_distort();
    }

    RCache.set_Stencil(FALSE);

    // An upscaler is the anti-aliasing while it runs: nothing spatial goes before it, and there
    // is exactly one temporal filter.
    GpuTimers.Begin(CGpuTimers::CombineAA);
    bool taa_ran = false; // the native temporal pass resolved this frame (combine_2 sharpens after it)
    if (!upscaling)
    {
        // TAA stacks on top of the spatial pass: SMAA removes staircases, this resolves the
        // jittered frames. The history pair is checked: CRT::create leaves the surface empty on a
        // format the device rejects, and the pass then simply does not run.
        const bool taa = ps_r__taa && s_taa && rt_taa_history && rt_taa_history->pRT &&
            rt_taa_resolve && rt_taa_resolve->pRT;

        // SMAA supersedes FXAA when both are enabled - one AA pass per frame.
        if (ps_r__smaa)
            phase_smaa();
        else if (ps_r2_fxaa)
            phase_fxaa();

        if (taa)
            phase_taa(m_previous);
        taa_ran = taa;
    }
    GpuTimers.End(CGpuTimers::CombineAA);
    GpuTimers.Begin(CGpuTimers::CombinePost);

    // Off, the five passes still ran with shaders compiled down to a copy of the scene - a full
    // frame of fill paid for nothing. The copy they ended in is what rt_Generic_0 already holds.
    if (RImplementation.o.advancedpp && ps_r2_sss_enable)
    {
        CGpuTimerScope gpu(CGpuTimers::PostShafts);
        phase_sunshafts();
    }

    // The finished render-size frame gives the next frame's shading rates their luminance; nothing
    // after this point shades at a reduced rate.
    da_vrs_luma_pass(RCache);
    da_vrs_reset(RCache);

    // The upscale slot (da_upscaler.h): the render-size scene into the display-size output, the
    // depth after it; from here on everything runs at the display size. Without an upscaler the
    // frame never leaves the one size and this is not reached.
    if (upscaling)
    {
        CGpuTimerScope gpu(CGpuTimers::PostUpscale);
        phase_upscale();
    }
    // The temporal pass has resolved the jitter: the flares and the tracers drawn after it are
    // not jittered (the next frame's view brings it back).
    else if (da_temporal_active())
        RCache.set_xform_project(Device.mProject);
    da_vrs_luma_upscaled_pass(RCache);

    // The motion blur's tiles, for combine_2's gather.
    {
        CGpuTimerScope gpu(CGpuTimers::PostMblur);
        phase_da_mblur(m_previous);
    }
    GpuTimers.Begin(CGpuTimers::PostFinal);

    // Combine everything + perform AA: into the back buffer itself, or into the image phase_pp reads while an effector
    // has something to change in it. At the display size either way: over an upscaler's output the G-buffer, the bloom
    // and the distortion mask are read by uv, and the viewport has to follow the size.
    const bool post_process = u_need_PP();
    if (post_process)
        u_setrt(RCache, rt_PostDisplay ? rt_PostDisplay : rt_Color, nullptr, nullptr, rt_Base_Depth);
    else
        u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb());
    if (upscaling)
        RImplementation.rmNormal(RCache);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    {
        PIX_EVENT(combine_2);

        struct v_aa
        {
            Fvector4 p;
            Fvector2 uv0;
            Fvector2 uv1;
            Fvector2 uv2;
            Fvector2 uv3;
            Fvector2 uv4;
            Fvector4 uv5;
            Fvector4 uv6;
        };

        float _w = float(Device.dwWidth);
        float _h = float(Device.dwHeight);
        float ddw = 1.f / _w;
        float ddh = 1.f / _h;
        p0.set(.5f / _w, .5f / _h);
        p1.set((_w + .5f) / _w, (_h + .5f) / _h);

        // Fill vertex buffer
        v_aa* pv = (v_aa*)RImplementation.Vertex.Lock(4, g_aa_AA->vb_stride, Offset);
        pv->p.set(EPS, float(_h + EPS), EPS, 1.f);
        pv->uv0.set(p0.x, p1.y);
        pv->uv1.set(p0.x - ddw, p1.y - ddh);
        pv->uv2.set(p0.x + ddw, p1.y + ddh);
        pv->uv3.set(p0.x + ddw, p1.y - ddh);
        pv->uv4.set(p0.x - ddw, p1.y + ddh);
        pv->uv5.set(p0.x - ddw, p1.y, p1.y, p0.x + ddw);
        pv->uv6.set(p0.x, p1.y - ddh, p1.y + ddh, p0.x);
        pv++;
        pv->p.set(EPS, EPS, EPS, 1.f);
        pv->uv0.set(p0.x, p0.y);
        pv->uv1.set(p0.x - ddw, p0.y - ddh);
        pv->uv2.set(p0.x + ddw, p0.y + ddh);
        pv->uv3.set(p0.x + ddw, p0.y - ddh);
        pv->uv4.set(p0.x - ddw, p0.y + ddh);
        pv->uv5.set(p0.x - ddw, p0.y, p0.y, p0.x + ddw);
        pv->uv6.set(p0.x, p0.y - ddh, p0.y + ddh, p0.x);
        pv++;
        pv->p.set(float(_w + EPS), float(_h + EPS), EPS, 1.f);
        pv->uv0.set(p1.x, p1.y);
        pv->uv1.set(p1.x - ddw, p1.y - ddh);
        pv->uv2.set(p1.x + ddw, p1.y + ddh);
        pv->uv3.set(p1.x + ddw, p1.y - ddh);
        pv->uv4.set(p1.x - ddw, p1.y + ddh);
        pv->uv5.set(p1.x - ddw, p1.y, p1.y, p1.x + ddw);
        pv->uv6.set(p1.x, p1.y - ddh, p1.y + ddh, p1.x);
        pv++;
        pv->p.set(float(_w + EPS), EPS, EPS, 1.f);
        pv->uv0.set(p1.x, p0.y);
        pv->uv1.set(p1.x - ddw, p0.y - ddh);
        pv->uv2.set(p1.x + ddw, p0.y + ddh);
        pv->uv3.set(p1.x + ddw, p0.y - ddh);
        pv->uv4.set(p1.x - ddw, p0.y + ddh);
        pv->uv5.set(p1.x - ddw, p0.y, p0.y, p1.x + ddw);
        pv->uv6.set(p1.x, p0.y - ddh, p0.y + ddh, p1.x);
        pv++;
        RImplementation.Vertex.Unlock(4, g_aa_AA->vb_stride);

        //	Set up variable
        Fvector2 vDofKernel;
        vDofKernel.set(0.5f / Device.dwWidth, 0.5f / Device.dwHeight);
        vDofKernel.mul(ps_r2_dof_kernel_size);

        // Draw COLOR
        RCache.set_Element(&final_pass);
        RCache.set_c("e_barrier", ps_r2_aa_barier.x, ps_r2_aa_barier.y, ps_r2_aa_barier.z, 0.f);
        RCache.set_c("e_weights", ps_r2_aa_weight.x, ps_r2_aa_weight.y, ps_r2_aa_weight.z, 0.f);
        RCache.set_c("e_kernel", ps_r2_aa_kernel, ps_r2_aa_kernel, ps_r2_aa_kernel, 0.f);
        set_da_mblur_constants(m_da_mblur_ran);
        RCache.set_c("aberration", ps_r2_aberration, ps_r2_aberration, ps_r2_aberration, ps_r2_aberration);
        RCache.set_c("vibrance", ps_r2_vibrance, ps_r2_vibrance, ps_r2_vibrance, ps_r2_vibrance);
        // Everything below that belongs to a mask - its dirt and the water on it - exists only
        // while there is glass in front of the eye.
        const bool visor_glass = env::frame().visor.Glass();
        // x: the float the older mask drivers write, which the visor's edge reflection keys on.
        // y: the visor's dirt glowing round bright light (USE_LENS_DIRT); r2_lensdirt only turns
        // it off for the session.
        RCache.set_c("lensdirt", ps_r2_lensdirt_value, (ps_r2_lensdirt && visor_glass) ? 1.f : 0.f, 0.f, 0.f);
        RCache.set_c("lenswater", ps_r2_lenswater_value, ps_r2_lenswater_value, ps_r2_lenswater_value,
            ps_r2_lenswater_value);
        // The water standing on the visor: whether there is a field at all, how much glass one
        // of its texels covers, and one texel in uv - everything da_visor.h needs to turn a
        // thickness into a slope in real millimetres rather than in texels of whatever grid the
        // preset happened to buy.
        if (rt_VisorDrops && visor_glass)
        {
            const float w = float(rt_VisorDrops->dwWidth), h = float(rt_VisorDrops->dwHeight);
            RCache.set_c("da_visor", 1.f, visor_width_m * 1000.f / w, 1.f / w, 1.f / h);
            // The projection's scales, so a refracted DIRECTION can be turned back into a place
            // on the screen: that is what makes a drop invert the world instead of magnifying it.
            RCache.set_c("da_visor2", Device.mProject._11, Device.mProject._22, 1.f, 0.f);
        }
        else
            RCache.set_c("da_visor", 0.f, 1.f, 1.f, 1.f);
        // y: the contrast-adaptive sharpening after the native TAA, at the upscalers' strength (they sharpen on their
        // own); not over the motion blur, whose streaks it would cut.
        RCache.set_c("lumasharpen", ps_r2_lumasharpen, taa_ran && !m_da_mblur_ran ? ps_r__upscale_sharpness : 0.f, 0.f, 0.f);
        // The menu's bloom slider scales the pyramid (0.7 is its default).
        RCache.set_c("da_bloom_params", m_da_bloom_ran ? ps_r__bloom * ps_r2_ls_bloom_kernel_scale / 0.7f : 0.f, 0.f,
            0.f, 0.f);
        RCache.set_c("da_lexp", m_da_lexp_strength, 0.f, 0.f, 0.f);
        const CNightVision::SState& nv = g_night_vision.Current();
        RCache.set_c("da_nv0", nv.level, nv.look.limit, nv.look.noise, nv.look.vignette);
        RCache.set_c("da_nv1", nv.look.tint.x, nv.look.tint.y, nv.look.tint.z, nv.look.colour);
        RCache.set_c("da_nv2", nv.look.halo, nv.disturbance, float(u64(Device.clock.simSeconds * 24.0) % 4096),
            float(Device.dwWidth) / float(Device.dwHeight));
        // A window over the main menu blurs the level under it (da_menu_blur.h): 7 pixels of a 1080-line
        // frame, at the frame's scale.
        const bool menu_blur = g_pGamePersistent && g_pGamePersistent->BackdropBlurAsked(Device.dwFrame);
        RCache.set_c("da_menu_blur", menu_blur ? 1.f : 0.f, 7.f * float(Device.dwRenderHeight) / 1080.f, 0.f, 0.f);
        RCache.set_c("temp", ps_r2_temp);
        Fvector3 dof;
        g_pGamePersistent->GetCurrentDof(dof);
        RCache.set_c("dof_params", dof.x, dof.y, dof.z, ps_r2_dof_sky);
        //.		RCache.set_c				("dof_params",	ps_r2_dof.x, ps_r2_dof.y, ps_r2_dof.z, ps_r2_dof_sky);
        RCache.set_c("dof_kernel", vDofKernel.x, vDofKernel.y, ps_r2_dof_kernel_size,
            g_pGamePersistent->GetScopeDofRadius());

        RCache.set_Geometry(g_aa_AA);
        RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
    RCache.set_Stencil(FALSE);

    PIX_EVENT(LENS_FLARES);
    // Both are drawn over the finished picture: a night vision tube shows them as light of its own (the bloom).
    if (g_night_vision.Current().level < 0.5f)
    {
        // XMS: the modules' glows, under the lens flares
        xms_glows_render();
        g_pGamePersistent->Environment().RenderFlares(); // lens-flares
    }
    GpuTimers.End(CGpuTimers::PostFinal);

    if (post_process)
    {
        PIX_EVENT(phase_pp);
        CGpuTimerScope gpu(CGpuTimers::PostPP);
        phase_pp();
    }
    // QA: the shading rates over the finished frame (r__vrs_debug).
    da_vrs_debug_pass(RCache);
    GpuTimers.End(CGpuTimers::CombinePost);

    // QA: the motion vectors over the finished frame (r__motion_vectors).
    if (ps_r__motion_vectors)
        phase_velocity_debug();

    //	Re-adapt luminance
    RCache.set_Stencil(FALSE);

    //*** exposure-pipeline-clear
    {
        std::swap(rt_LUM_pool[0], rt_LUM_pool[1]);
    }

#ifdef DEBUG
    RCache.set_CullMode(CULL_CCW);
    static xr_vector<Fplane> saved_dbg_planes;
    if (bDebug)
        saved_dbg_planes = dbg_planes;
    else
        dbg_planes = saved_dbg_planes;
    for (const Fplane& P : dbg_planes)
    {
        Fvector zero;
        zero.mul(P.n, P.d);

        Fvector L_dir, L_up = P.n, L_right;
        L_dir.set(0, 0, 1);
        if (_abs(L_up.dotproduct(L_dir)) > .99f)
            L_dir.set(1, 0, 0);
        L_right.crossproduct(L_up, L_dir);
        L_right.normalize();
        L_dir.crossproduct(L_right, L_up);
        L_dir.normalize();

        Fvector p0, p1, p2, p3;
        float sz = 100.f;
        p0.mad(zero, L_right, sz).mad(L_dir, sz);
        p1.mad(zero, L_right, sz).mad(L_dir, -sz);
        p2.mad(zero, L_right, -sz).mad(L_dir, -sz);
        p3.mad(zero, L_right, -sz).mad(L_dir, +sz);
        RCache.dbg_DrawTRI(Fidentity, p0, p1, p2, 0xffffffff);
        RCache.dbg_DrawTRI(Fidentity, p2, p3, p0, 0xffffffff);
    }

    static xr_vector<dbg_line_t> saved_dbg_lines;
    if (bDebug)
        saved_dbg_lines = dbg_lines;
    else
        dbg_lines = saved_dbg_lines;
    for (dbg_line_t& line : dbg_lines)
        RCache.dbg_DrawLINE(Fidentity, line.P0, line.P1, line.color);
#endif

// ********************* Debug
#ifdef DEBUG
    dbg_spheres.clear();
    dbg_lines.clear();
    dbg_planes.clear();
#endif
}

void CRenderTarget::phase_wallmarks()
{
    // Targets
    RCache.set_RT(nullptr, 2);
    RCache.set_RT(nullptr, 1);
    u_setrt(RCache, rt_Color, nullptr, nullptr, rt_Render_Depth);
    // Stencil	- draw only where stencil >= 0x1
    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00);
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable(gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN | gvk::COLORWRITEENABLE_BLUE);
}

// The gloss lies in the albedo's alpha, the normal in the position target's xy: every other channel is kept by the
// masks. phase_wallmarks undoes them.
void CRenderTarget::phase_decals(CBackend& cmd_list, bool surface)
{
    u_setrt(cmd_list, rt_Color, surface ? rt_Position : ref_rt{}, nullptr, rt_Render_Depth);
}

// After the pass is set: its blend state discards any mask set before it (CStateManager::SetBlendState).
void CRenderTarget::phase_decals_masks(CBackend& cmd_list)
{
    cmd_list.set_ColorWriteEnable(0, ps_r__wmark_gbuf > 1 ? gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_ALPHA : gvk::COLORWRITEENABLE_ALPHA);
    cmd_list.set_ColorWriteEnable(1, gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN);
}

void CRenderTarget::phase_combine_volumetric()
{
    PIX_EVENT(phase_combine_volumetric);
    u32 Offset = 0;

    //	TODO: Remove half pixel offset here
    u_setrt(RCache, rt_Generic_0, nullptr, nullptr, rt_Render_Depth);
    {
        // Fill VB
        float scale_X = float(Device.dwRenderWidth) / float(TEX_jitter);
        float scale_Y = float(Device.dwRenderHeight) / float(TEX_jitter);

        // Fill vertex buffer
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
        pv++;
        pv->set(-1, -1, 0, 0, 0, 0, 0);
        pv++;
        pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
        pv++;
        pv->set(1, -1, 1, 0, 0, scale_X, 0);
        pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

        // Draw
        RCache.set_Element(s_combine_volumetric->E[0]);
        // RCache.set_Geometry			(g_combine_VP		);
        RCache.set_Geometry(g_combine);
        RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}
} // namespace xray::render
