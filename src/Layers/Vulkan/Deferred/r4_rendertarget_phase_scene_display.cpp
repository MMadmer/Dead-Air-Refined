// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

namespace xray::render
{
void CRenderTarget::phase_scene_display(const ref_rt& target, SceneDisplay element)
{
    PIX_EVENT(phase_scene_display);

    u_setrt(RCache, target, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
    RCache.SetViewport({ 0.f, 0.f, float(target->dwWidth), float(target->dwHeight), 0.f, 1.f });
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // The da_fullscreen.vs quad: xy is the clip-space position, zw the texture coordinate.
    u32 offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_scene_display->E[u32(element)]);
    RCache.set_Geometry(g_combine);
    RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

void CRenderTarget::show_scene(bool displayed)
{
    if (m_scene_displayed == displayed)
        return;
    phase_scene_display(rt_Generic, displayed ? SceneDisplay::Display : SceneDisplay::Light);
    exchange_scene();
    m_scene_displayed = displayed;
}

void CRenderTarget::scene_for(const ShaderElement& reader) { show_scene(!states_light(reader)); }
} // namespace xray::render
