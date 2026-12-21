#include "stdafx.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "Layers/Vulkan/Render/dxEnvironmentRender.h"
#include "Layers/Vulkan/Render/xms_glows.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "da_async.h"
#include "da_vrs.h"
#include "da_rt.h"

#define STENCIL_CULL 0

// Declared before the render namespace opens, or the extern would name a
// xray::render::*::g_da_level_has_water that nothing defines. The variable lives in the engine
// (xr_ioc_cmd.cpp) and is set by the level's water-body sweep in xrGame.
extern ENGINE_API bool g_da_level_has_water;

namespace xray::render::RENDER_NAMESPACE
{
// Accumulated ground wetness, published by the rain_params binder (r2.cpp). Gates the
// scene grab below together with the water-reflection knob.
extern float g_da_rain_wetness;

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
    HW.get_context(RCache.context_id)->CopyResource(rt_Generic_0->pSurface, rt_Generic->pSurface);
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

    const auto renderPass = [&](const ref_rt& target, ref_selement element, pcstr constant = nullptr,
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
    HW.get_context(RCache.context_id)->CopyResource(rt_Generic_0->pSurface, rt_Generic->pSurface);
}

void CRenderTarget::phase_combine()
{
    ZoneScoped;
    PIX_EVENT(phase_combine);

    //	TODO: DX11: Remove half pixel offset
    bool _menu_pp = g_pGamePersistent ? g_pGamePersistent->OnRenderPPUI_query() : false;

    u32 Offset = 0;
    Fvector2 p0, p1;

    //*** exposure-pipeline
    u32 gpu_id = Device.dwFrame % HW.Caps.iGPUNum;
    {
        t_LUM_src->surface_set(rt_LUM_pool[gpu_id * 2 + 0]->pSurface);
        t_LUM_dest->surface_set(rt_LUM_pool[gpu_id * 2 + 1]->pSurface);
    }

    // The compute jobs of this frame end here: the ripple step they made is published, and the
    // GTAO job's result is what the AO slot below finds.
    da_async_join(RCache);

    // The AO slot: ray traced AO, else GTAO already done as a job, else today's techniques.
    GpuTimers.Begin(CGpuTimers::CombineAO);
    const bool rt_ao = da_rt_ao_pass(RCache);
    // The job's GTAO left its filtered AO for the temporal pass, as the inline one does.
    const bool async_ao = !rt_ao && da_async_ao_done();
    if (async_ao)
        phase_gtao_temporal(RCache);
    if (!rt_ao && !async_ao)
    {
        if (ps_r_ssao_mode == ssao_mode_gtao && s_gtao)
        {
            // GTAO: pre-render + guided filter into rt_gtao_cur, the temporal pass below into
            // rt_ssao_temp; combine_1 samples it as s_occ (USE_GTAO). s_gtao exists only when the
            // mode was active at renderer start and MSAA is off - otherwise fall through to the
            // inline paths.
            phase_gtao(RCache);
            phase_gtao_temporal(RCache);
        }
        else if (s_hdao_cs)
        {
            phase_hdao();
        }
        else
        {
            if (RImplementation.o.ssao_opt_data)
            {
                phase_downsamp();
                // phase_ssao();
            }
            else if (RImplementation.o.ssao_blur_on)
            {
                phase_ssao();
            }
        }
    }
    GpuTimers.End(CGpuTimers::CombineAO);

    // The ray traced light of the surroundings, which combine_1 reads in place of the sky's cube times the hemisphere.
    da_rt_gi_pass(RCache);
    // The glossy surfaces' ray traced reflections, which combine_1 reads in place of the sky's cube.
    da_rt_gloss_pass(RCache);
    // Without them, what the screen shows of the world (r4_rendertarget_phase_ssr.cpp).
    phase_ssr(RCache);

    // low/hi RTs (and the linear colour the next frame's glossy reflections reuse)
    {
        CGpuTimerScope gpu_clear(CGpuTimers::CombineClear);
        static const ref_rt none;
        // One copy of the frame, read next frame: the traced glossy reflections', else the screen-space reflections'.
        const ref_rt* gloss_scene = _menu_pp ? nullptr : da_rt_gloss_scene_target();
        if (!gloss_scene && !_menu_pp)
            gloss_scene = ssr_scene_target();
        u_setrt(RCache, rt_Generic_0_r, rt_Generic_1_r, gloss_scene ? *gloss_scene : none, rt_MSAADepth);
        // Clear to zero
        RCache.ClearRT(rt_Generic_0_r, {});
        RCache.ClearRT(rt_Generic_1_r, {});
        if (gloss_scene)
            RCache.ClearRT((*gloss_scene)->pRT, {});
    }
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    BOOL split_the_scene_to_minimize_wait = FALSE;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE))
        split_the_scene_to_minimize_wait = TRUE;

    // draw skybox
    if (1)
    {
        //	Moved to shader!
        // RCache.set_ColorWriteEnable					();
        //	Moved to shader!
        // RCache.set_Z(FALSE);
        CGpuTimerScope gpu_clouds(CGpuTimers::Clouds);
        g_pGamePersistent->Environment().RenderSky();

        // The deck: a full-screen pass over the sky pixels, in place of the stock cloud dome
        // (whose cap never reached the zenith). See r4_rendertarget_phase_clouds.cpp.
        phase_clouds_composite();

        //	Moved to shader!
        // RCache.set_Z(TRUE);
    }

    // if (RImplementation.o.bug)	{
    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    if (RImplementation.o.nvstencil)
    {
        u_stencil_optimize(RCache, CRenderTarget::SO_Combine);
        RCache.set_ColorWriteEnable();
    }
    //}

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
    if (!_menu_pp)
    {
        PIX_EVENT(combine_1);
        CGpuTimerScope gpu_combine1(CGpuTimers::Combine1);
        // Compute params
        CEnvDescriptorMixer& envdesc = g_pGamePersistent->Environment().CurrentEnv;
        const float minamb = 0.001f;
        Fvector4 ambclr =
        {
            std::max(envdesc.ambient.x * 2.f, minamb),
            std::max(envdesc.ambient.y * 2.f, minamb),
            std::max(envdesc.ambient.z * 2.f, minamb),
            0
        };
        ambclr.mul(ps_r2_sun_lumscale_amb);

        Fvector4 envclr = envdesc.env_color;
        envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.z *= 2 * ps_r2_sun_lumscale_hemi;

        Fvector4 fogclr = {envdesc.fog_color.x, envdesc.fog_color.y, envdesc.fog_color.z, 0};
        Fvector4 sunclr, sundir;

        float fSSAONoise = 2.0f;
        fSSAONoise *= tan(deg2rad(67.5f / 2.0f));
        fSSAONoise /= tan(deg2rad(Device.fFOV / 2.0f));

        float fSSAOKernelSize = 150.0f;
        fSSAOKernelSize *= tan(deg2rad(67.5f / 2.0f));
        fSSAOKernelSize /= tan(deg2rad(Device.fFOV / 2.0f));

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

        /*
        // Fill VB
        //float	_w					= float(Device.dwWidth);
        //float	_h					= float(Device.dwHeight);
        //p0.set						(.5f/_w, .5f/_h);
        //p1.set						((_w+.5f)/_w, (_h+.5f)/_h );
        //p0.set						(.5f/_w, .5f/_h);
        //p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        Fvector4* pv				= (Fvector4*)	RImplementation.Vertex.Lock	(4,g_combine_VP->vb_stride,Offset);
        //pv->set						(hclip(EPS,		_w),	hclip(_h+EPS,	_h),	p0.x, p1.y);	pv++;
        //pv->set						(hclip(EPS,		_w),	hclip(EPS,		_h),	p0.x, p0.y);	pv++;
        //pv->set						(hclip(_w+EPS,	_w),	hclip(_h+EPS,	_h),	p1.x, p1.y);	pv++;
        //pv->set						(hclip(_w+EPS,	_w),	hclip(EPS,		_h),	p1.x, p0.y);	pv++;
        pv->set						(-1,	1,	0, 1);	pv++;
        pv->set						(-1,	-1,	0, 0);	pv++;
        pv->set						(1,		1,	1, 1);	pv++;
        pv->set						(1,		-1,	1, 0);	pv++;
        RImplementation.Vertex.Unlock		(4,g_combine_VP->vb_stride);
        */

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

        RCache.set_c("ssao_noise_tile_factor", fSSAONoise);
        RCache.set_c("ssao_kernel_size", fSSAOKernelSize);

        if (!RImplementation.o.msaa)
            RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
        else
        {
            RCache.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, 0x81, 0);
            RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            if (RImplementation.o.msaa_opt)
            {
                RCache.set_Element(s_combine_msaa[0]->E[0]);
                RCache.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x81, 0x81, 0);
                RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            }
            else
            {
                for (u32 i = 0; i < RImplementation.o.msaa_samples; ++i)
                {
                    RCache.set_Element(s_combine_msaa[i]->E[0]);
                    RCache.StateManager.SetSampleMask(u32(1) << i);
                    RCache.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x81, 0x81, 0);
                    RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
                }
                RCache.StateManager.SetSampleMask(0xffffffff);
            }
            RCache.set_Stencil(FALSE, gvk::CMP_EQUAL, 0x01, 0xff, 0);
        }
    }

    // Scene-grab for water screen-space reflections. The water shader ray-marches the lit
    // frame through s_image, but water is drawn by the forward pass below straight INTO
    // rt_Generic_0 - a render target cannot be sampled while it is bound, so the shader reads
    // a copy taken just before the water goes in. Without this, s_image keeps whatever texture
    // the previous pass left in the slot.
    // Water needs it whatever the reflection knob says: the surface composites its own
    // background, so s_image is the REFRACTED scene behind the water and not only the mirror.
    // Gated on the level actually having liquid collision - most of the Zone has none, and that
    // is where the saving is.
    // Skipped when nothing else will read it this frame either: water reflections off (Minimum
    // preset) and the puddle pass either off or dry. A stale copy is fine then - no shader
    // samples it. Level 1 of the puddle reflection reads no scene (sky only); the grab is for
    // the march.
    const bool puddles_read_grab = ps_r__puddles && ps_r__puddles_refl >= 2 &&
        ps_r__puddles_refl_power > 0.f && g_da_rain_wetness >= 0.01f;
    // The upscaler's reactive mask is this grab against the finished scene, water or not. Native TAA
    // weighs its history by the same mask (smoke, fire, glass and rain carry no motion vectors).
    const bool upscaling = da_upscaler_active();
    const bool taa_reactive = !upscaling && ps_r__taa && s_taa && s_upscale && rt_Reactive && !_menu_pp;
    // The bloom takes what the forward passes add to the scene from the same grab.
    const bool opaque_grab = rt_SSR && (g_da_level_has_water || ps_r_water_reflection > 0 || puddles_read_grab ||
        upscaling || taa_reactive || da_rt_wants_scene_grab() || da_bloom_wanted());
    if (opaque_grab)
    {
        PIX_EVENT(scene_grab_for_SSLR);
        CGpuTimerScope gpu_grab(CGpuTimers::CombineGrab);
        // rt_Generic_0(_r) is still bound from the combine above; Direct3D 11 will not copy from a
        // bound RT, so park the output on another RT first (re-bound right after).
        u_setrt(RCache, rt_Generic_1_r, nullptr, nullptr, rt_MSAADepth);

        if (RImplementation.o.msaa)
        {
            rt_Generic_0_r->resolve_into(*rt_SSR); // MSAA -> single-sampled copy
        }
        else
        {
            gvk::Resource* src = rt_Generic_0->pTexture->surface_get();
            gvk::Resource* dst = rt_SSR->pTexture->surface_get();
            if (src && dst)
                HW.get_context(CHW::IMM_CTX_ID)->CopyResource(dst, src);
            _RELEASE(src);
            _RELEASE(dst);
        }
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
        u_setrt(RCache, rt_Generic_0_r, nullptr, nullptr, rt_MSAADepth); // LDR RT
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        //	TODO: DX11: CHeck this!
        // g_pGamePersistent->Environment().RenderClouds	();
        // The water's motion vectors are drawn after this pass, which consumes its draw lists.
        phase_water_velocity_collect();
        {
            da_vrs_scope vrs(RCache, VrsPass::Forward);
            RImplementation.render_forward();
        }
        if (g_pGamePersistent)
        {
            CGpuTimerScope gpu_ppui(CGpuTimers::FwdPPUI);
            g_pGamePersistent->OnRenderPPUI_main(); // PP-UI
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
    GpuTimers.End(CGpuTimers::CombineForward);

    // The motion vectors the G-buffer does not carry: the sky, then the water surface over it.
    GpuTimers.Begin(CGpuTimers::CombineVelocity);
    phase_sky_velocity();
    phase_water_velocity();

    // Everything the upscaler cannot track with motion vectors is on the scene by now (the
    // forward passes and the volumetric light); what follows is screen-space post.
    if (upscaling || (taa_reactive && rt_SSR))
        phase_reactive();
    GpuTimers.End(CGpuTimers::CombineVelocity);
    m_taa_reactive = taa_reactive && rt_SSR;

    // Perform blooming filter and distortion if needed
    RCache.set_Stencil(FALSE);

    if (RImplementation.o.msaa)
    {
        // we need to resolve rt_Generic_1_r into rt_Generic_1
        rt_Generic_0_r->resolve_into(*rt_Generic_0);
        rt_Generic_1_r->resolve_into(*rt_Generic_1);
    }

    // for msaa we need a resolved color buffer - Holger
    GpuTimers.Begin(CGpuTimers::CombineBloom);
    phase_bloom(); // HDR RT invalidated here
    phase_da_bloom(opaque_grab);
    GpuTimers.End(CGpuTimers::CombineBloom);

    // RImplementation.rmNormal();
    // u_setrt(rt_Generic_1,0,0,get_base_zb());

    // Distortion filter
    auto& dsgraph = RImplementation.get_imm_context();
    BOOL bDistort = RImplementation.o.distortion_enabled; // This can be modified
    {
        if (dsgraph.mapDistort.empty() && dsgraph.mapHUDDistort.empty() && !_menu_pp)
            bDistort = FALSE;
        if (bDistort)
        {
            PIX_EVENT(render_distort_objects);
            CGpuTimerScope gpu_distort(CGpuTimers::CombineDistort);
            u_setrt(RCache, rt_Generic_1_r, nullptr, nullptr, rt_MSAADepth); // Now RT is a distortion mask
            RCache.ClearRT(rt_Generic_1_r, color_rgba(127, 127, 0, 127));
            RCache.set_CullMode(CULL_CCW);
            RCache.set_Stencil(FALSE);
            RCache.set_ColorWriteEnable();
            dsgraph.render_distort();
        }
    }

    RCache.set_Stencil(FALSE);

    // An upscaler is the anti-aliasing while it runs: nothing spatial goes before it, and there
    // is exactly one temporal filter.
    GpuTimers.Begin(CGpuTimers::CombineAA);
    bool taa_ran = false; // the native temporal pass resolved this frame (combine_2 sharpens after it)
    if (!upscaling)
    {
        // TAA stacks on top of the spatial pass: SMAA removes staircases, this resolves the
        // jittered frames. Needs the single-sampled G-buffer position (s_taa is only created
        // without MSAA) and skips menus - the paused background has no valid history. The
        // history pair is checked as well: CRT::create leaves the surface empty on a format the
        // device rejects, and the pass then simply does not run.
        const bool taa = ps_r__taa && s_taa && !_menu_pp && rt_taa_history && rt_taa_history->pRT &&
            rt_taa_resolve && rt_taa_resolve->pRT;

        // SMAA supersedes FXAA when both are enabled - one AA pass per frame. Before TAA its
        // frame stays in rt_Generic for the resolve (no copy back).
        if (ps_r__smaa)
            phase_smaa(!taa);
        else if (ps_r2_fxaa)
            phase_fxaa();

        if (taa)
            phase_taa(m_previous, ps_r__smaa != 0);
        taa_ran = taa;
    }
    GpuTimers.End(CGpuTimers::CombineAA);
    GpuTimers.Begin(CGpuTimers::CombinePost);

    // Off, the five passes still ran with shaders compiled down to a copy of the scene - a full
    // frame of fill paid for nothing. The copy they ended in is what rt_Generic_0 already holds.
    if (!_menu_pp && RImplementation.o.advancedpp && ps_r2_sss_enable)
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
    da_vrs_luma_upscaled_pass(RCache); // [dx12:vrs] hook

    // The motion blur's tiles, for combine_2's gather.
    {
        CGpuTimerScope gpu(CGpuTimers::PostMblur);
        phase_da_mblur(m_previous);
    }
    GpuTimers.Begin(CGpuTimers::PostFinal);

    // PP enabled ?
    //	Render to RT texture to be able to copy RT even in windowed mode.
    BOOL PP_Complex = u_need_PP();
    if (_menu_pp)
        PP_Complex = FALSE;

    // HOLGER - HACK
    PP_Complex = TRUE;

    // Combine everything + perform AA
    if (upscaling)
    {
        // At the display size, over the upscaler's output; the G-buffer, the bloom and the
        // distortion mask are read by uv. The viewport has to follow the size.
        u_setrt(RCache, rt_PostDisplay, nullptr, nullptr, rt_Base_Depth);
        RImplementation.rmNormal(RCache);
    }
    else if (RImplementation.o.msaa)
    {
        if (PP_Complex)
            u_setrt(RCache, rt_Generic, nullptr, nullptr, rt_Base_Depth); // LDR RT
        else
            u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), 0, 0, get_base_zb());
    }
    else
    {
        if (PP_Complex)
            u_setrt(RCache, rt_Color, nullptr, nullptr, rt_Base_Depth); // LDR RT
        else
            u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), 0, 0, get_base_zb());
    }
    //. u_setrt				( Device.dwWidth,Device.dwHeight, get_base_rt(), NULL, NULL, get_base_zb());
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    if (1)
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
        if (!RImplementation.o.msaa)
        {
            // The same elements over rt_Upscaled while an upscaler runs.
            const ref_shader& combine = upscaling ? s_combine_display : s_combine;
            if (ps_r2_ls_flags.test(R2FLAG_AA))
                RCache.set_Element(combine->E[bDistort ? 3 : 1]); // look at blender_combine.cpp
            else
                RCache.set_Element(combine->E[bDistort ? 4 : 2]); // look at blender_combine.cpp
        }
        else
        {
            if (ps_r2_ls_flags.test(R2FLAG_AA))
                RCache.set_Element(s_combine_msaa[0]->E[bDistort ? 3 : 1]); // look at blender_combine.cpp
            else
                RCache.set_Element(s_combine_msaa[0]->E[bDistort ? 4 : 2]); // look at blender_combine.cpp
        }
        RCache.set_c("e_barrier", ps_r2_aa_barier.x, ps_r2_aa_barier.y, ps_r2_aa_barier.z, 0.f);
        RCache.set_c("e_weights", ps_r2_aa_weight.x, ps_r2_aa_weight.y, ps_r2_aa_weight.z, 0.f);
        RCache.set_c("e_kernel", ps_r2_aa_kernel, ps_r2_aa_kernel, ps_r2_aa_kernel, 0.f);
        set_da_mblur_constants(m_da_mblur_ran);
        RCache.set_c("aberration", ps_r2_aberration, ps_r2_aberration, ps_r2_aberration, ps_r2_aberration);
        RCache.set_c("vibrance", ps_r2_vibrance, ps_r2_vibrance, ps_r2_vibrance, ps_r2_vibrance);
        // Everything below that belongs to a mask - its dirt and the water on it - exists only
        // while there is glass in front of the eye.
        const bool visor_glass = g_pGamePersistent && g_pGamePersistent->Environment().visor_glass();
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
        // A menu window over the whole screen blurs the level under it (da_menu_blur.h): 7 pixels of a 1080-line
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

    //	if FP16-BLEND !not! supported - draw flares here, overwise they are already in the bloom target
    /* if (!RImplementation.o.fp16_blend)*/
    PIX_EVENT(LENS_FLARES);
    // XMS: the modules' glows, under the lens flares
    xms_glows_render();
    g_pGamePersistent->Environment().RenderFlares(); // lens-flares
    GpuTimers.End(CGpuTimers::PostFinal);

    //	PP-if required
    if (PP_Complex)
    {
        PIX_EVENT(phase_pp);
        CGpuTimerScope gpu(CGpuTimers::PostPP);
        phase_pp();
    }
    // QA: the shading rates over the finished frame (r__vrs_debug).
    da_vrs_debug_pass(RCache);
    GpuTimers.End(CGpuTimers::CombinePost);

    // QA: the motion vectors over the finished frame (r__motion_vectors).
    if (ps_r__motion_vectors && !_menu_pp)
        phase_velocity_debug();

    //	Re-adapt luminance
    RCache.set_Stencil(FALSE);

    //*** exposure-pipeline-clear
    {
        std::swap(rt_LUM_pool[gpu_id * 2 + 0], rt_LUM_pool[gpu_id * 2 + 1]);
    }

#ifdef DEBUG
    RCache.set_CullMode(CULL_CCW);
    static xr_vector<Fplane> saved_dbg_planes;
    if (bDebug)
        saved_dbg_planes = dbg_planes;
    else
        dbg_planes = saved_dbg_planes;
    if (1)
        for (u32 it = 0; it < dbg_planes.size(); it++)
        {
            Fplane& P = dbg_planes[it];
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
    if (1)
        for (u32 it = 0; it < dbg_lines.size(); it++)
        {
            RCache.dbg_DrawLINE(Fidentity, dbg_lines[it].P0, dbg_lines[it].P1, dbg_lines[it].color);
        }
#endif

// ********************* Debug
/*
if (0)		{
    u32		C					= color_rgba	(255,255,255,255);
    float	_w					= float(Device.dwWidth)/3;
    float	_h					= float(Device.dwHeight)/3;

    // draw light-spheres
#ifdef DEBUG
    if (0) for (u32 it=0; it<dbg_spheres.size(); it++)
    {
        Fsphere				S	= dbg_spheres[it].first;
        Fmatrix				M;
        u32				ccc		= dbg_spheres[it].second.get();
        M.scale					(S.R,S.R,S.R);
        M.translate_over		(S.P);
        RCache.dbg_DrawEllipse	(M,ccc);
        RCache.dbg_DrawAABB		(S.P,.05f,.05f,.05f,ccc);
    }
#endif
    // Draw quater-screen quad textured with our direct-shadow-map-image
    if (1)
    {
        u32							IX=0,IY=1;
        p0.set						(.5f/_w, .5f/_h);
        p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        FVF::TL* pv					= (FVF::TL*) RImplementation.Vertex.Lock	(4,g_combine->vb_stride,Offset);
        pv->set						((IX+0)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
        pv->set						((IX+0)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++;
        RImplementation.Vertex.Unlock		(4,g_combine->vb_stride);

        // Draw COLOR
        RCache.set_Shader			(s_combine_dbg_0);
        RCache.set_Geometry			(g_combine);
        RCache.Render				(gvk::PT_TRIANGLELIST,Offset,0,4,0,2);
    }

    // Draw quater-screen quad textured with our accumulator
    if (0)
    {
        u32							IX=1,IY=1;
        p0.set						(.5f/_w, .5f/_h);
        p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        FVF::TL* pv					= (FVF::TL*) RImplementation.Vertex.Lock	(4,g_combine->vb_stride,Offset);
        pv->set						((IX+0)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
        pv->set						((IX+0)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++;
        RImplementation.Vertex.Unlock		(4,g_combine->vb_stride);

        // Draw COLOR
        RCache.set_Shader			(s_combine_dbg_1);
        RCache.set_Geometry			(g_combine);
        RCache.Render				(gvk::PT_TRIANGLELIST,Offset,0,4,0,2);
    }
}
*/
#ifdef DEBUG
    dbg_spheres.clear();
    dbg_lines.clear();
    dbg_planes.clear();
#endif
}

void CRenderTarget::phase_wallmarks()
{
    // Targets
    RCache.set_RT(NULL, 2);
    RCache.set_RT(NULL, 1);
    u_setrt(RCache, rt_Color, nullptr, nullptr, rt_MSAADepth);
    // Stencil	- draw only where stencil >= 0x1
    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00);
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable(gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN | gvk::COLORWRITEENABLE_BLUE);
}

// The decals' share of the G-buffer: the gloss in the albedo's alpha, the normal in its own channels (the position
// target's xy in the optimised layout) - every other channel kept by the write masks; phase_wallmarks undoes them.
void CRenderTarget::phase_wallmarks_gbuf()
{
    const bool opt = RImplementation.o.gbuffer_opt;
    u_setrt(RCache, rt_Color, opt ? rt_Position : rt_Normal, nullptr, rt_MSAADepth);
    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00);
    RCache.set_CullMode(CULL_CCW);
}

// After the pass is set: its blend state discards any mask set before it (CStateManager::SetBlendState).
void CRenderTarget::phase_wallmarks_gbuf_masks()
{
    const bool opt = RImplementation.o.gbuffer_opt;
    RCache.set_ColorWriteEnable(0, ps_r__wmark_gbuf > 1 ? gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_ALPHA : gvk::COLORWRITEENABLE_ALPHA);
    RCache.set_ColorWriteEnable(1, opt ? gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN :
                                          gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN | gvk::COLORWRITEENABLE_BLUE);
}

void CRenderTarget::phase_combine_volumetric()
{
    PIX_EVENT(phase_combine_volumetric);
    u32 Offset = 0;

    //	TODO: DX11: Remove half pixel offset here
    u_setrt(RCache, rt_Generic_0_r, rt_Generic_1_r, nullptr, rt_MSAADepth);

    //	Sets limits to both render targets
    RCache.set_ColorWriteEnable(gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN | gvk::COLORWRITEENABLE_BLUE);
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
    RCache.set_ColorWriteEnable();
}
} // namespace xray::render::RENDER_NAMESPACE
