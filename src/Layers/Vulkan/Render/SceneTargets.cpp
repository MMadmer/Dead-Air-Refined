#include "stdafx.h"
#include "SceneTargets.h"
#include "da_temporal.h"
#include "xrEngine/Accessibility.h"

namespace xray::render
{
void SceneTargets::u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, gvk::DepthStencilView* zb)
{
    VERIFY(_1 || zb);
    if (_1)
    {
        dwWidth[cmd_list.context_id] = _1->dwWidth;
        dwHeight[cmd_list.context_id] = _1->dwHeight;
    }
    else
        cmd_list.get_ZB_dimensions(zb, dwWidth[cmd_list.context_id], dwHeight[cmd_list.context_id]);

    if (_1)
        cmd_list.set_RT(_1->pRT, 0);
    else
        cmd_list.set_RT(nullptr, 0);
    if (_2)
        cmd_list.set_RT(_2->pRT, 1);
    else
        cmd_list.set_RT(nullptr, 1);
    if (_3)
        cmd_list.set_RT(_3->pRT, 2);
    else
        cmd_list.set_RT(nullptr, 2);
    cmd_list.set_ZB(zb);
    //	RImplementation.rmNormal				();
}

void SceneTargets::u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, gvk::DepthStencilView* zb)
{
    VERIFY(_1 || zb);
    if (_1)
    {
        dwWidth[cmd_list.context_id] = _1->dwWidth;
        dwHeight[cmd_list.context_id] = _1->dwHeight;
    }
    else
        cmd_list.get_ZB_dimensions(zb, dwWidth[cmd_list.context_id], dwHeight[cmd_list.context_id]);

    if (_1)
        cmd_list.set_RT(_1->pRT, 0);
    else
        cmd_list.set_RT(nullptr, 0);
    if (_2)
        cmd_list.set_RT(_2->pRT, 1);
    else
        cmd_list.set_RT(nullptr, 1);
    cmd_list.set_ZB(zb);
    //	RImplementation.rmNormal				();
}

void SceneTargets::u_setrt(CBackend& cmd_list, u32 W, u32 H, gvk::RenderTargetView* _1, gvk::RenderTargetView* _2, gvk::RenderTargetView* _3,
    gvk::DepthStencilView* zb)
{
    // VERIFY									(_1);
    dwWidth[cmd_list.context_id] = W;
    dwHeight[cmd_list.context_id] = H;
    // VERIFY									(_1);
    cmd_list.set_RT(_1, 0);
    cmd_list.set_RT(_2, 1);
    cmd_list.set_RT(_3, 2);
    cmd_list.set_ZB(zb);
    //	RImplementation.rmNormal				();
}

void SceneTargets::u_setrt_scene_base(CBackend& cmd_list)
{
    if (!da_upscaler_active())
        u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb());
    else
        u_setrt(cmd_list, Device.dwRenderWidth, Device.dwRenderHeight, nullptr, nullptr, nullptr, rt_Render_Depth);
}

void SceneTargets::phase_scene_begin_parallel(CBackend& cmd_list, bool velocity)
{
    // Velocity: what phase_scene_begin decided; it clears them before this list runs.
    if (velocity)
        u_setrt(cmd_list, rt_Position, rt_Color, rt_Velocity, rt_Render_Depth);
    else
        u_setrt(cmd_list, rt_Position, rt_Color, rt_Render_Depth);
    cmd_list.xforms.m_motion_pass = velocity;
    cmd_list.marks_objects = g_accessibility.marks != 0;
    RImplementation.rmNormal(cmd_list);
    cmd_list.set_Stencil(
        TRUE, gvk::CMP_ALWAYS, 0x01, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_ColorWriteEnable();
}

void SceneTargets::phase_decals(CBackend& cmd_list, bool surface)
{
    u_setrt(cmd_list, rt_Color, surface ? rt_Position : ref_rt{}, nullptr, rt_Render_Depth);
}

// After the pass is set: its blend state discards any mask set before it (CStateManager::SetBlendState).
void SceneTargets::phase_decals_masks(CBackend& cmd_list)
{
    cmd_list.set_ColorWriteEnable(0, ps_r__wmark_gbuf > 1 ? gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_ALPHA : gvk::COLORWRITEENABLE_ALPHA);
    cmd_list.set_ColorWriteEnable(1, gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN);
}

void SceneTargets::copy_depth(CBackend& cmd_list)
{
    HW.get_context(cmd_list.context_id)->CopyResource(rt_depth_copy->pSurface, rt_Render_Depth->pSurface);
}
} // namespace xray::render
