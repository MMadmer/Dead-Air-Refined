// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// People, mutants and things in colours of their own, for a player who does not tell them from the world
// (AccessibilityOptions::marks). An object's mark goes into three free bits of the stencil with its pixels
// (CBackend::set_StencilMark), so what stands before it hides it as always. The lights take those bits over: right after the
// G-buffer the marks are moved into a target and the bits are given back.

#include "stdafx.h"

#include "xrEngine/Accessibility.h"

namespace xray::render
{
void CRenderTarget::phase_marks()
{
    PIX_EVENT(phase_marks);
    if (!rt_Marks)
    {
        rt_Marks.create(r2_RT_marks, Device.dwRenderWidth, Device.dwRenderHeight, gvk::FMT_L8, 1);
        s_marks.create("da_marks");
    }

    u_setrt(RCache, rt_Marks, nullptr, nullptr, rt_Render_Depth);
    RCache.ClearRT(rt_Marks, {});
    RCache.SetViewport({ 0.f, 0.f, float(rt_Marks->dwWidth), float(rt_Marks->dwHeight), 0.f, 1.f });
    RCache.set_CullMode(CULL_NONE);
    RCache.set_ColorWriteEnable();

    // da_fullscreen.vs: xy is the clip-space position, zw the texture coordinate.
    u32 offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_marks->E[0]);
    RCache.set_Geometry(g_combine);
    constexpr u32 shift = CBackend::k_stencil_mark_shift, bits = 0x07 << shift;
    for (u32 mark = 1; mark < u32(SceneMark::Count); ++mark)
    {
        RCache.set_Stencil(TRUE, gvk::CMP_EQUAL, mark << shift, bits, bits, gvk::LEGACY_STENCILOP_KEEP,
            gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_KEEP);
        RCache.set_c("da_mark", float(mark) / 255.f, 0.f, 0.f, 0.f);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    }
    m_marks_frame = Device.dwFrame;
}
} // namespace xray::render
