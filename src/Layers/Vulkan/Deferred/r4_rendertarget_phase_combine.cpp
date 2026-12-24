#include "stdafx.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrEngine/NightVision.h"
#include "Layers/Vulkan/Render/dxEnvironmentRender.h"
#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/SceneOutput.h"
#include "Layers/Vulkan/Render/xms_glows.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "da_vrs.h"
#include "da_rt.h"

#include <optional>

namespace xray::render
{
namespace
{
// The corner of a full-screen quad of the scene's filters (g_aa_AA): its texture coordinates and its neighbours'.
struct FilterVertex
{
    Fvector4 p;
    Fvector2 uv0;
    Fvector2 uv1;
    Fvector2 uv2;
    Fvector2 uv3;
    Fvector2 uv4;
    Fvector4 uv5;
    Fvector4 uv6;

    void set(float x, float y, float u, float v, float du, float dv)
    {
        p.set(x, y, EPS, 1.f);
        uv0.set(u, v);
        uv1.set(u - du, v - dv);
        uv2.set(u + du, v + dv);
        uv3.set(u + du, v - dv);
        uv4.set(u - du, v + dv);
        uv5.set(u - du, v, v, u + du);
        uv6.set(u, v - dv, v + dv, u);
    }
};

// Over a target of `size` pixels, with the coordinates p0 in its first corner and p1 in the last. The place in the buffer.
u32 filter_quad(const ref_geom& geom, const Fvector2& size, const Fvector2& p0, const Fvector2& p1, float du, float dv)
{
    u32 offset = 0;
    auto* vertex = static_cast<FilterVertex*>(RImplementation.Vertex.Lock(4, geom->vb_stride, offset));
    vertex++->set(EPS, size.y + EPS, p0.x, p1.y, du, dv);
    vertex++->set(EPS, EPS, p0.x, p0.y, du, dv);
    vertex++->set(size.x + EPS, size.y + EPS, p1.x, p1.y, du, dv);
    vertex->set(size.x + EPS, EPS, p1.x, p0.y, du, dv);
    RImplementation.Vertex.Unlock(4, geom->vb_stride);
    return offset;
}
} // namespace

// What the passes of the frame's end hand on to one another.
struct CRenderTarget::FrameEnd
{
    // From the sky to the volumetric light, what is drawn into the scene is linear light.
    std::optional<scene_output::Stage> linear_scene;
    // This frame's view space to the previous frame's clip space: TAA's reprojection without motion vectors, and the
    // camera's motion for the motion blur.
    Fmatrix previous;
    ShaderElement* final_pass = nullptr; // that ends the scene (blender_combine.cpp)
    bool upscaling = da_upscaler_active();
    bool distort = false; // something in sight bends the picture
    bool taa_ran = false; // the native temporal pass resolved this frame (combine_2 sharpens after it)
    bool post_process = false; // there is something to change in the finished picture (u_need_PP)
};

void CRenderTarget::exchange_scene()
{
    rt_Generic_0->swap_surface(RCache, *rt_Generic);
    m_scene_exchanged = !m_scene_exchanged;
}

void CRenderTarget::restore_scene()
{
    if (m_scene_exchanged)
        exchange_scene();
    m_scene_displayed = false;
}

void CRenderTarget::phase_fxaa()
{
    PIX_EVENT(phase_fxaa);
    scene_for(*s_fxaa->E[0]);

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
    exchange_scene();
}

void CRenderTarget::phase_sunshafts()
{
    PIX_EVENT(phase_sunshafts);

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

        const u32 offset = filter_quad(g_aa_AA, {width, height}, p0, p1, inverseWidth, inverseHeight);
        RCache.set_Element(element);
        if (constant)
            RCache.set_c(constant, x, y, z, 0.f);
        RCache.set_Geometry(g_aa_AA);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    };

    scene_for(*s_sunshafts->E[0]);
    {
        // The mask and its blurs; the last pass mixes the scene and keeps full rate.
        da_vrs_scope vrs(RCache, VrsPass::SunshaftsBlur);
        renderPass(rt_SunShaftsMask, s_sunshafts->E[0]);
        renderPass(rt_SunShaftsMaskSmoothed, s_sunshafts->E[1]);
        // z = 1: the first pass reads the sky mask and weighs the shafts by how much of the sun's disk it sees.
        renderPass(rt_SunShaftsPass0, s_sunshafts->E[2], "SSParams", ps_r2_sss_phase1, ps_r2_sss_radius, 1.f);
        renderPass(rt_SunShaftsMaskSmoothed, s_sunshafts->E[3], "SSParams", ps_r2_sss_phase2, ps_r2_sss_radius);
    }
    scene_for(*s_sunshafts->E[4]);
    renderPass(rt_Generic, s_sunshafts->E[4], "SSParamsDISPLAY", ps_r2_sss_intensity, ps_r2_sss_blend);
    exchange_scene();
}

// The ambient occlusion: ray traced, else the screen's, else none.
void CRenderTarget::pass_occlusion()
{
    bool occlusion = da_rt_ao_pass(RCache);
    if (!occlusion && ps_r_ssao_mode != ssao_mode_off)
    {
        ao_create();
        phase_gtao(RCache);
        phase_gtao_temporal(RCache);
        occlusion = true;
    }
    t_ao->surface_set(occlusion ? static_cast<gvk::Resource*>(rt_ssao_temp->pSurface) : m_ao_none);
}

// The sky, the clouds and what the lamps lit.
void CRenderTarget::pass_combine(FrameEnd& end)
{
    // The passes below exchange the images of the scene's two targets: it begins in its own.
    restore_scene();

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

    end.linear_scene.emplace(RCache, rt_Generic_0->pRT);

    // draw skybox
    {
        CGpuTimerScope gpu_clouds(CGpuTimers::Clouds);
        g_pGamePersistent->Environment().RenderSky();

        // The deck: a full-screen pass over the sky pixels, in place of the stock cloud dome
        // (whose cap never reached the zenith). See r4_rendertarget_phase_clouds.cpp.
        phase_clouds_composite();
    }

    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1

    {
        // (new-camera) -> (world) -> (old_viewproj)
        const bool historyValid = m_mblur_history_valid && m_mblur_frame + 1 == Device.dwFrame && !da_history_reset();
        if (historyValid)
            end.previous.mul(m_mblur_viewproj, Device.mInvView);
        else
            end.previous.set(Device.mProject);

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

        float scale_X = float(Device.dwRenderWidth) / float(TEX_jitter);
        float scale_Y = float(Device.dwRenderHeight) / float(TEX_jitter);

        // Fill vertex buffer
        u32 Offset = 0;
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
        RCache.set_Geometry(g_combine);

        RCache.set_c("L_ambient", ambclr);

        RCache.set_c("Ldynamic_color", sunclr);
        RCache.set_c("Ldynamic_dir", sundir);

        RCache.set_c("env_color", envclr);
        RCache.set_c("fog_color", fogclr);

        // The original's ssao.ps, which a mod's combine_1.ps may include: its kernel and its noise were chosen at a field of
        // view of 67.5 degrees.
        const float ssao_scale = tanf(deg2rad(67.5f / 2.f)) / tanf(deg2rad(Device.fFOV / 2.f));
        RCache.set_c("ssao_kernel_size", 150.f * ssao_scale);
        RCache.set_c("ssao_noise_tile_factor", 2.f * ssao_scale);

        RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}

// The scene as combine_1 left it, in a copy a shader can read while the passes below draw into the scene: the water
// refracts and mirrors it, the puddles and the traced reflections take what they show from it, the exposure is
// measured from it, and the bloom and the reactive mask tell from it what the forward passes did to the scene.
void CRenderTarget::pass_grab()
{
    PIX_EVENT(opaque_scene_grab);
    // The layer does not copy from a target that is bound: the next pass binds its own.
    for (u32 slot = 0; slot < 3; ++slot)
        RCache.set_RT(nullptr, slot);

    HW.get_context(CHW::IMM_CTX_ID)->CopyResource(rt_SSR->pSurface, rt_Generic_0->pSurface);
    if (RImplementation.scene_copy_displayed)
    {
        if (!rt_SSR_display)
            rt_SSR_display.create(r2_RT_SSR_display, rt_SSR->dwWidth, rt_SSR->dwHeight, kSceneFormat);
        phase_scene_display(rt_SSR_display, SceneDisplay::Display);
    }
}

void CRenderTarget::pass_reflections()
{
    // Ray traced reflections, from the same frame copy, before anything reads them.
    da_rt_reflections_pass(RCache);
    if (RImplementation.traced_displayed && da_rt_live(RtEffect::Reflections))
    {
        if (!rt_Traced_display)
            rt_Traced_display.create(r2_RT_rt_refl_display, rt_SSR->dwWidth, rt_SSR->dwHeight, kSceneFormat);
        phase_scene_display(rt_Traced_display, SceneDisplay::TracedDisplay);
    }

    // Puddle reflections - here and only here: the frame copy is taken (that is what gets
    // reflected) and water is not drawn yet (or puddles would reflect water that then gets
    // drawn over them).
    da_vrs_scope vrs(RCache, VrsPass::PuddleRefl);
    CGpuTimerScope gpu_puddles(CGpuTimers::CombinePuddles);
    phase_da_puddle_refl();
}

void CRenderTarget::pass_forward(FrameEnd& end)
{
    {
        PIX_EVENT(Forward_rendering);
        u_setrt(RCache, rt_Generic_0, nullptr, nullptr, rt_Render_Depth);
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        // The water's motion vectors are drawn after this pass, which consumes its draw lists.
        phase_water_velocity_collect();
        {
            da_vrs_scope vrs(RCache, VrsPass::Forward);
            RImplementation.render_forward();
        }
    }

    // The volumetric light goes over all of it.
    if (m_bHasActiveVolumetric)
    {
        da_vrs_scope vrs(RCache, VrsPass::VolumetricCombine);
        CGpuTimerScope gpu_volumetric(CGpuTimers::FwdVolumetric);
        phase_combine_volumetric();
    }
    end.linear_scene.reset();
}

void CRenderTarget::pass_reactive(FrameEnd& end)
{
    // The motion vectors the G-buffer does not carry: the sky, then the water surface over it.
    phase_sky_velocity();
    phase_water_velocity();

    // Everything the motion vectors do not follow is on the scene by now (the forward passes and the volumetric light);
    // what follows is screen-space post. The upscaler and the native TAA weigh their history by the mask of it.
    m_taa_reactive = taa_ready() && s_upscale && rt_Reactive;
    if (end.upscaling || m_taa_reactive)
        phase_reactive();
}

void CRenderTarget::pass_exposure(FrameEnd& end)
{
    RCache.set_Stencil(FALSE);

    auto& dsgraph = RImplementation.get_imm_context();
    end.distort = RImplementation.o.distortion_enabled && !(dsgraph.mapDistort.empty() && dsgraph.mapHUDDistort.empty());
    // Over rt_Upscaled while an upscaler runs.
    const ref_shader& combine = end.upscaling ? s_combine_display : s_combine;
    end.final_pass = &*combine->E[(ps_r2_ls_flags.test(R2FLAG_AA) ? 1 : 2) + (end.distort ? 2 : 0)];

    // The engine's final pass reads the meter's picture under a distortion alone, a mod's may read it always.
    const ref_ctable& final_reads = end.final_pass->passes[0]->constants;
    phase_exposure(final_reads && final_reads->find("s_bloom"));
}

void CRenderTarget::pass_distortion(const FrameEnd& end)
{
    if (!end.distort)
        return;
    PIX_EVENT(render_distort_objects);
    CGpuTimerScope gpu_distort(CGpuTimers::CombineDistort);
    u_setrt(RCache, rt_Generic_1, nullptr, nullptr, rt_Render_Depth); // Now RT is a distortion mask
    RCache.ClearRT(rt_Generic_1, color_rgba(127, 127, 0, 127));
    RCache.set_CullMode(CULL_CCW);
    RCache.set_Stencil(FALSE);
    RCache.set_ColorWriteEnable();
    RImplementation.get_imm_context().render_distort();
}

// An upscaler is the anti-aliasing while it runs: nothing spatial goes before it, and there is exactly one temporal
// filter.
void CRenderTarget::pass_antialiasing(FrameEnd& end)
{
    RCache.set_Stencil(FALSE);
    if (end.upscaling)
        return;
    // SMAA supersedes FXAA when both are enabled - one AA pass per frame.
    if (ps_r__smaa)
        phase_smaa();
    else if (ps_r2_fxaa)
        phase_fxaa();

    // TAA stacks on top of the spatial pass: SMAA removes staircases, this resolves the jittered frames.
    end.taa_ran = taa_ready();
    if (end.taa_ran)
        phase_taa(end.previous);
}

void CRenderTarget::pass_sunshafts()
{
    // Off, its shaders would be a copy of the scene, which rt_Generic_0 holds already.
    if (!RImplementation.o.advancedpp || !ps_r2_sss_enable)
        return;
    CGpuTimerScope gpu(CGpuTimers::PostShafts);
    phase_sunshafts();
}

void CRenderTarget::pass_upscale(const FrameEnd& end)
{
    show_scene(false);
    // The finished render-size frame gives the next frame's shading rates their luminance; nothing
    // after this point shades at a reduced rate.
    da_vrs_luma_pass(RCache);
    da_vrs_reset(RCache);

    // The upscale slot (da_upscaler.h): the render-size scene into the display-size output, the
    // depth after it; from here on everything runs at the display size. Without an upscaler the
    // frame never leaves the one size and this is not reached.
    if (end.upscaling)
    {
        CGpuTimerScope gpu(CGpuTimers::PostUpscale);
        phase_upscale();
    }
    // The temporal pass has resolved the jitter: the flares and the tracers drawn after it are
    // not jittered (the next frame's view brings it back).
    else if (da_temporal_active())
        RCache.set_xform_project(Device.mProject);
    da_vrs_luma_upscaled_pass(RCache);
}

// The motion blur's tiles, for combine_2's gather.
void CRenderTarget::pass_motion_blur(const FrameEnd& end)
{
    CGpuTimerScope gpu(CGpuTimers::PostMblur);
    phase_da_mblur(end.previous);
}

// Combine everything + perform AA: into the back buffer itself, or into the image phase_pp reads while there is
// something to change in it. At the display size either way: over an upscaler's output the G-buffer, the bloom
// and the distortion mask are read by uv, and the viewport has to follow the size.
void CRenderTarget::pass_display(FrameEnd& end)
{
    CGpuTimerScope gpu(CGpuTimers::PostFinal);
    if (!end.upscaling)
        scene_for(*end.final_pass);
    else if (!states_light(*end.final_pass))
        phase_scene_display(rt_Upscaled_display, SceneDisplay::UpscaledDisplay);
    end.post_process = u_need_PP();
    if (end.post_process)
        u_setrt(RCache, rt_PostDisplay ? rt_PostDisplay : rt_Color, nullptr, nullptr, rt_Base_Depth);
    else
        u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb());
    if (end.upscaling)
        RImplementation.rmNormal(RCache);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    {
        PIX_EVENT(combine_2);

        const float w = float(Device.dwWidth), h = float(Device.dwHeight);
        const u32 offset = filter_quad(
            g_aa_AA, {w, h}, {.5f / w, .5f / h}, {(w + .5f) / w, (h + .5f) / h}, 1.f / w, 1.f / h);

        //	Set up variable
        Fvector2 vDofKernel;
        vDofKernel.set(0.5f / Device.dwWidth, 0.5f / Device.dwHeight);
        vDofKernel.mul(ps_r2_dof_kernel_size);

        // Draw COLOR
        RCache.set_Element(end.final_pass);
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
            const float texels_x = float(rt_VisorDrops->dwWidth), texels_y = float(rt_VisorDrops->dwHeight);
            RCache.set_c("da_visor", 1.f, visor_width_m * 1000.f / texels_x, 1.f / texels_x, 1.f / texels_y);
            // The projection's scales, so a refracted DIRECTION can be turned back into a place
            // on the screen: that is what makes a drop invert the world instead of magnifying it.
            RCache.set_c("da_visor2", Device.mProject._11, Device.mProject._22, 1.f, 0.f);
        }
        else
            RCache.set_c("da_visor", 0.f, 1.f, 1.f, 1.f);
        // y: the contrast-adaptive sharpening after the native TAA, at the upscalers' strength (they sharpen on their
        // own); not over the motion blur, whose streaks it would cut.
        RCache.set_c("lumasharpen", ps_r2_lumasharpen, end.taa_ran && !m_da_mblur_ran ? ps_r__upscale_sharpness : 0.f, 0.f, 0.f);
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
        Fvector3 dof;
        g_pGamePersistent->GetCurrentDof(dof);
        RCache.set_c("dof_params", dof.x, dof.y, dof.z, ps_r2_dof_sky);
        RCache.set_c("dof_kernel", vDofKernel.x, vDofKernel.y, ps_r2_dof_kernel_size,
            g_pGamePersistent->GetScopeDofRadius());

        RCache.set_Geometry(g_aa_AA);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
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
}

void CRenderTarget::pass_post_process(const FrameEnd& end)
{
    if (end.post_process)
    {
        PIX_EVENT(phase_pp);
        CGpuTimerScope gpu(CGpuTimers::PostPP);
        phase_pp();
    }
    // QA: the shading rates over the finished frame (r__vrs_debug), the motion vectors (r__motion_vectors).
    da_vrs_debug_pass(RCache);
    if (ps_r__motion_vectors)
        phase_velocity_debug();
}

void CRenderTarget::phase_combine()
{
    PIX_EVENT(phase_combine);

    // Neighbours of one timer are measured together.
    struct Step
    {
        FramePass pass;
        CGpuTimers::Slot timer;
        void (*run)(CRenderTarget& target, FrameEnd& end);
    };
    using enum FramePass;
    constexpr CGpuTimers::Slot none = CGpuTimers::Count;
    static constexpr Step steps[] = {
        // What combine_1 reads.
        {Occlusion, CGpuTimers::CombineAO, [](CRenderTarget& target, FrameEnd&) { target.pass_occlusion(); }},
        // The ray traced light of the surroundings, in place of the sky's cube times the hemisphere.
        {GlobalIllumination, none, [](CRenderTarget&, FrameEnd&) { da_rt_gi_pass(RCache); }},
        // The glossy surfaces' ray traced reflections, in place of the sky's cube.
        {Gloss, none, [](CRenderTarget&, FrameEnd&) { da_rt_gloss_pass(RCache); }},
        // Without them, what the screen shows of the world.
        {ScreenReflections, none,
            [](CRenderTarget& target, FrameEnd&) {
                target.phase_ssr(RCache);
                da_rt_debug_pass();
            }},
        {Combine, none, [](CRenderTarget& target, FrameEnd& end) { target.pass_combine(end); }},
        {Grab, CGpuTimers::CombineGrab, [](CRenderTarget& target, FrameEnd&) { target.pass_grab(); }},
        {Reflections, none, [](CRenderTarget& target, FrameEnd&) { target.pass_reflections(); }},
        {Forward, CGpuTimers::CombineForward, [](CRenderTarget& target, FrameEnd& end) { target.pass_forward(end); }},
        {Reactive, CGpuTimers::CombineVelocity, [](CRenderTarget& target, FrameEnd& end) { target.pass_reactive(end); }},
        {Exposure, CGpuTimers::CombineBloom, [](CRenderTarget& target, FrameEnd& end) { target.pass_exposure(end); }},
        {Bloom, CGpuTimers::CombineBloom, [](CRenderTarget& target, FrameEnd&) { target.phase_da_bloom(); }},
        {LocalExposure, CGpuTimers::CombineBloom, [](CRenderTarget& target, FrameEnd&) { target.phase_da_local_exposure(); }},
        {Distortion, none, [](CRenderTarget& target, FrameEnd& end) { target.pass_distortion(end); }},
        {AntiAliasing, CGpuTimers::CombineAA, [](CRenderTarget& target, FrameEnd& end) { target.pass_antialiasing(end); }},
        {SunShafts, CGpuTimers::CombinePost, [](CRenderTarget& target, FrameEnd&) { target.pass_sunshafts(); }},
        {Upscale, CGpuTimers::CombinePost, [](CRenderTarget& target, FrameEnd& end) { target.pass_upscale(end); }},
        {MotionBlur, CGpuTimers::CombinePost, [](CRenderTarget& target, FrameEnd& end) { target.pass_motion_blur(end); }},
        {Display, CGpuTimers::CombinePost, [](CRenderTarget& target, FrameEnd& end) { target.pass_display(end); }},
        {PostProcess, CGpuTimers::CombinePost, [](CRenderTarget& target, FrameEnd& end) { target.pass_post_process(end); }},
    };
    // The order the targets' lives are planned by (FrameTargets.cpp), no pass left out.
    static_assert([] {
        for (u32 i = 0; i < std::size(steps); ++i)
        {
            if (u32(steps[i].pass) != u32(Occlusion) + i)
                return false;
        }
        return u32(Occlusion) + std::size(steps) == u32(Menu);
    }());

    t_LUM_src->surface_set(rt_LUM_pool[0]->pSurface);
    t_LUM_dest->surface_set(rt_LUM_pool[1]->pSurface);

    FrameEnd end;
    CGpuTimers::Slot timer = none;
    for (const Step& step : steps)
    {
        if (step.timer != timer)
        {
            if (timer != none)
                GpuTimers.End(timer);
            timer = step.timer;
            if (timer != none)
                GpuTimers.Begin(timer);
        }
        enter_frame_pass(step.pass);
        step.run(*this, end);
    }
    GpuTimers.End(timer);
    enter_frame_pass(FramePass::Count);

    // The luminance the frame has measured is the one the next frame starts from.
    std::swap(rt_LUM_pool[0], rt_LUM_pool[1]);
    RCache.set_Stencil(FALSE);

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
        RCache.set_Geometry(g_combine);
        RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}
} // namespace xray::render
