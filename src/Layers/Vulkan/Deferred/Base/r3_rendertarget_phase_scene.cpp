#include "stdafx.h"

namespace xray::render
{
// startup
void CRenderTarget::phase_scene_prepare()
{
    PIX_EVENT(phase_scene_prepare);

    // da_sky_velocity.ps tells the sky by position z == 0: the clear is what makes it so where nothing is drawn.
    u_setrt(RCache, rt_Position, nullptr, nullptr, rt_Render_Depth);
    RCache.ClearRT(rt_Position, {});
    // The colour lies in shared memory (FrameTargets.h): without the clear it begins with another target's bits.
    RCache.ClearRT(rt_Color, {});
    RCache.ClearZB(rt_Render_Depth, 1.0f, 0);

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
    // MRT 2 holds the motion vectors on the frames that want them (shaders/r3/da_velocity.h).
    // Every G-buffer shader writes them; with nothing bound there the write goes nowhere.
    const bool velocity = rt_Velocity && (da_motion_vectors_active() || ps_r__motion_vectors);
    if (velocity)
    {
        u_setrt(RCache, rt_Position, rt_Color, rt_Velocity, rt_Render_Depth);
        // Once a frame: a split scene begins twice and its second part adds to the first.
        if (m_velocity_frame != Device.dwFrame)
        {
            RCache.ClearRT(rt_Velocity, {});
            m_velocity_frame = Device.dwFrame;
        }
    }
    else
        u_setrt(RCache, rt_Position, rt_Color, rt_Render_Depth);
    // Movers report their previous transforms only while the vectors are drawn.
    RCache.xforms.m_motion_pass = velocity;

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
    // Velocity: what phase_scene_begin decided; it clears them before this list runs.
    if (velocity)
        u_setrt(cmd_list, rt_Position, rt_Color, rt_Velocity, rt_Render_Depth);
    else
        u_setrt(cmd_list, rt_Position, rt_Color, rt_Render_Depth);
    cmd_list.xforms.m_motion_pass = velocity;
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
