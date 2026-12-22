#include "stdafx.h"

namespace xray::render::RENDER_NAMESPACE
{
void CRenderTarget::u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, gvk::DepthStencilView* zb)
{
    VERIFY(_1 || zb);
    if (_1)
    {
        dwWidth[cmd_list.context_id] = _1->dwWidth;
        dwHeight[cmd_list.context_id] = _1->dwHeight;
    }
    else
        cmd_list.get_ZB_dimensions(zb, RImplementation.o.msaa, dwWidth[cmd_list.context_id], dwHeight[cmd_list.context_id]);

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

void CRenderTarget::u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, gvk::DepthStencilView* zb)
{
    VERIFY(_1 || zb);
    if (_1)
    {
        dwWidth[cmd_list.context_id] = _1->dwWidth;
        dwHeight[cmd_list.context_id] = _1->dwHeight;
    }
    else
        cmd_list.get_ZB_dimensions(zb, RImplementation.o.msaa, dwWidth[cmd_list.context_id], dwHeight[cmd_list.context_id]);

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

void CRenderTarget::u_setrt(CBackend& cmd_list, u32 W, u32 H, gvk::RenderTargetView* _1, gvk::RenderTargetView* _2, gvk::RenderTargetView* _3,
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
} // namespace xray::render::RENDER_NAMESPACE
