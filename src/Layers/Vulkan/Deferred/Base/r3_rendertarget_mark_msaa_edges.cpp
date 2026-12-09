#include "stdafx.h"

namespace xray::render::RENDER_NAMESPACE
{
void CRenderTarget::mark_msaa_edges()
{
    u32 Offset;
    float d_Z = EPS_S, d_W = 1.f;
    u32 C = color_rgba(255, 255, 255, 255);

    // Fill vertex buffer
    FVF::TL2uv* pv = (FVF::TL2uv*)RImplementation.Vertex.Lock(4, g_combine_2UV->vb_stride, Offset);
    pv->set(-1, -1,   0, d_W, C, 0, 1, 0, 0);
    pv++;
    pv->set(-1,  1, d_Z, d_W, C, 0, 0, 0, 0);
    pv++;
    pv->set( 1, -1, d_Z, d_W, C, 1, 1, 0, 0);
    pv++;
    pv->set( 1,  1, d_Z, d_W, C, 1, 0, 0, 0);
    pv++;
    RImplementation.Vertex.Unlock(4, g_combine_2UV->vb_stride);
    u_setrt(RCache, nullptr, nullptr, nullptr, rt_MSAADepth);
    RCache.set_Element(s_mark_msaa_edges->E[0]);
    RCache.set_Geometry(g_combine_2UV);
    RCache.set_Stencil(TRUE, gvk::CMP_ALWAYS, 0x80, 0xFF, 0x80,
        gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
    RCache.set_ColorWriteEnable(FALSE);
    RCache.set_ZFunc(gvk::CMP_ALWAYS);
    RCache.set_Z(FALSE);
    RCache.set_CullMode(gvk::LEGACY_CULL_NONE);
    RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    RCache.set_ColorWriteEnable();
}
} // namespace xray::render::RENDER_NAMESPACE
