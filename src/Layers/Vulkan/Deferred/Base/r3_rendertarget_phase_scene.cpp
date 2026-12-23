#include "stdafx.h"

namespace xray::render
{
// startup
void CRenderTarget::phase_scene_prepare()
{
    PIX_EVENT(phase_scene_prepare);

    const auto& env = g_pGamePersistent->Environment().CurrentEnv;
    const float fValue = env.m_fSunShaftsIntensity * g_pGamePersistent->Environment().cloud_sun_visibility;

    //	TODO: Check if complete clear of _ALL_ rendertargets will increase
    //	FPS. Make check for SLI configuration.
    if (RImplementation.o.advancedpp && (ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES | R2FLAG_DOF | R2FLAG_VOLUMETRIC_LIGHTS) ||
                                            ((ps_r_sun_shafts > 0) && (fValue >= 0.0001)) || (ps_r_ssao > 0)))
    {
        //	TODO: Check if we need to set RT here.
        u_setrt(RCache, Device.dwRenderWidth, Device.dwRenderHeight, rt_Position->pRT, nullptr, nullptr, rt_MSAADepth);

        const Fcolor color{}; // black
        RCache.ClearRT(rt_Position, color);
        if (!RImplementation.o.msaa)
            RCache.ClearZB(rt_Render_Depth, 1.0f, 0);
        else
        {
            RCache.ClearRT(rt_Color, color);
            RCache.ClearRT(rt_Accumulator, color);
            RCache.ClearZB(rt_MSAADepth, 1.0f, 0);
            RCache.ClearZB(get_base_zb(), 1.0f, 0);
        }
    }
    else
    {
        //	TODO: Check if we need to set RT here.
        if (!da_upscaler_active())
            u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, rt_MSAADepth);
        else // the display-size back buffer cannot pair with the render-size depth
            u_setrt(RCache, Device.dwRenderWidth, Device.dwRenderHeight, nullptr, nullptr, nullptr, rt_MSAADepth);
        RCache.ClearZB(rt_MSAADepth, 1.0f, 0);
        // da_sky_velocity.ps tells the sky by position z == 0: without this clear it would keep the
        // z of whatever covered those pixels in an earlier frame.
        if (rt_Velocity && RImplementation.o.gbuffer_opt && (da_motion_vectors_active() || ps_r__motion_vectors))
            RCache.ClearRT(rt_Position, {});
    }

    // The scene's viewport: nothing between here and the first pass that sets one would give the
    // render size back after the display-size frame before (the sizes equal without an upscaler).
    if (da_upscaler_active())
        RImplementation.rmNormal(RCache);

    //	Igor: for volumetric lights
    m_bHasActiveVolumetric = false;
    //	Clear later if try to draw volumetric
}

// begin
void CRenderTarget::phase_scene_begin()
{
    // Targets, use accumulator for temporary storage
    if (!RImplementation.o.gbuffer_opt)
    {
        u_setrt(RCache, rt_Position, rt_Normal, rt_Color, rt_MSAADepth);
    }
    else
    {
        // MRT 2 holds the motion vectors on the frames that want them (shaders/r3/da_velocity.h).
        // Every G-buffer shader writes them; with nothing bound there the write goes nowhere.
        const bool velocity = rt_Velocity && (da_motion_vectors_active() || ps_r__motion_vectors);
        const ref_rt& albedo = rt_Color;
        if (velocity)
        {
            u_setrt(RCache, rt_Position, albedo, rt_Velocity, rt_MSAADepth);
            // Once a frame: a split scene begins twice and its second part adds to the first.
            if (m_velocity_frame != Device.dwFrame)
            {
                RCache.ClearRT(rt_Velocity, {});
                m_velocity_frame = Device.dwFrame;
            }
        }
        else
            u_setrt(RCache, rt_Position, albedo, rt_MSAADepth);
        // Movers report their previous transforms only while the vectors are drawn.
        RCache.xforms.m_motion_pass = velocity;
    }

    // Stencil - write 0x1 at pixel pos
    RCache.set_Stencil(
        TRUE, gvk::CMP_ALWAYS, 0x01, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);

    // Misc		- draw only front-faces
    //	TODO: siable two-sided stencil here
    // CHK_DX(HW.pDevice->SetRenderState	( gvk::RS_TWOSIDEDSTENCILMODE,FALSE				));
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable();
}

void CRenderTarget::phase_scene_begin_parallel(CBackend& cmd_list, bool velocity)
{
    if (!RImplementation.o.gbuffer_opt)
    {
        const ref_rt& third = rt_Color;
        u_setrt(cmd_list, rt_Position, rt_Normal, third, rt_MSAADepth);
    }
    else
    {
        // Velocity: what phase_scene_begin decided; it clears them before this list runs.
        const ref_rt& albedo = rt_Color;
        if (velocity)
            u_setrt(cmd_list, rt_Position, albedo, rt_Velocity, rt_MSAADepth);
        else
            u_setrt(cmd_list, rt_Position, albedo, rt_MSAADepth);
        cmd_list.xforms.m_motion_pass = velocity;
    }
    RImplementation.rmNormal(cmd_list);
    cmd_list.set_Stencil(
        TRUE, gvk::CMP_ALWAYS, 0x01, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_ColorWriteEnable();
}

// end
void CRenderTarget::phase_scene_end()
{
    // The motion vectors belong to the G-buffer alone: nothing drawn after it may land in them,
    // and a target still bound reads as zeros to the passes that sample it.
    if (RCache.xforms.m_motion_pass)
    {
        RCache.set_RT(nullptr, 2);
        RCache.xforms.m_motion_pass = false;
    }
}
} // namespace xray::render
