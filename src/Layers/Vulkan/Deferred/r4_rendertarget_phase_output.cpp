// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The finished picture handed to the display (docs/dead-air/OUTPUT_TRANSFORM.md, section 4). In sRGB the base target is
// the swap chain's buffer and nothing is left to do. In HDR the base target holds the same codes in half floats, 1.0
// being the paper white and the highlights above it, so the scene, the interface and the console mix as they do in sRGB;
// here the codes become the display's, once, at the frame's end.

#include "stdafx.h"

namespace xray::render
{
namespace
{
// The elements of da_output.s.
constexpr u32 kToDisplay = 0;
constexpr u32 kToSdr = 4;
} // namespace

void CRenderTarget::output_pass(const ref_rt& target, u32 element)
{
    u_setrt(RCache, target, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
    RCache.SetViewport({ 0.f, 0.f, float(target->dwWidth), float(target->dwHeight), 0.f, 1.f });
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);
    RCache.set_ColorWriteEnable();
    // The interface leaves its last clip rectangle on.
    RCache.set_Scissor(nullptr);

    // da_fullscreen.vs: xy is the clip-space position, zw the texture coordinate.
    u32 offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_output->E[element]);
    RCache.set_Geometry(g_combine);
    RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

void CRenderTarget::phase_output()
{
    if (!rt_Output)
        return;
    PIX_EVENT(phase_output);
    output_pass(rt_Output, kToDisplay);
}

void CRenderTarget::copy_output(const ref_rt& target)
{
    PIX_EVENT(copy_output);
    if (rt_Output)
    {
        output_pass(target, kToDisplay);
        return;
    }
    // The back buffer may not stay bound while it is the source of the copy.
    u_setrt(RCache, Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
    HW.get_context(CHW::IMM_CTX_ID)->CopyResource(target->pSurface, rt_Base[HW.CurrentBackBuffer]->pSurface);
}

gvk::Texture2D* CRenderTarget::sdr_picture()
{
    if (!rt_Output)
        return rt_Base[HW.CurrentBackBuffer]->pSurface;
    PIX_EVENT(sdr_picture);
    if (!rt_OutputSdr)
        rt_OutputSdr.create(r2_RT_output_sdr, Device.dwWidth, Device.dwHeight, gvk::FMT_A8R8G8B8, 1);
    output_pass(rt_OutputSdr, kToSdr);
    // Whatever is drawn on the picture next finds it bound.
    u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb());
    return rt_OutputSdr->pSurface;
}
} // namespace xray::render
