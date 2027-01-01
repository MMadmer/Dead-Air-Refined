// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The finished picture handed to the display (docs/dead-air/OUTPUT_TRANSFORM.md, section 4). In sRGB the base target is
// the swap chain's buffer and nothing is left to do. In HDR the base target holds the same codes in half floats, 1.0
// being the paper white and the highlights above it, so the scene, the interface and the console mix as they do in sRGB;
// here the codes become the display's, once, at the frame's end. A player who does not tell some colours apart has them
// moved into the ones he does here too, over the interface as over the scene (AccessibilityOptions::sight); the captures
// keep the picture as it is.

#include "stdafx.h"

#include "xrEngine/Accessibility.h"

namespace xray::render
{
namespace
{
// The elements of da_output.s.
constexpr u32 kToDisplay = 0;
constexpr u32 kSight = 2;
constexpr u32 kToSdr = 4;

// How an eye without one kind of cones sees light, Rec. 709 (Machado, Oliveira, Fernandes 2009, of the full severity).
constexpr float kSeen[3][3][3] = {
    { { 0.152286f, 1.052583f, -0.204868f }, { 0.114503f, 0.786281f, 0.099216f }, { -0.003882f, -0.048116f, 1.051998f } },
    { { 0.367322f, 0.860646f, -0.227968f }, { 0.280085f, 0.672501f, 0.047413f }, { -0.011820f, 0.042940f, 0.968881f } },
    { { 1.255528f, -0.076749f, -0.178779f }, { -0.078411f, 0.930809f, 0.147602f }, { 0.004733f, 0.691367f, 0.303900f } },
};
// Where the share of a colour goes that such an eye loses: into the ones it does tell apart.
constexpr float kMoved[3][3][3] = {
    { { 0.f, 0.f, 0.f }, { 0.7f, 1.f, 0.f }, { 0.7f, 0.f, 1.f } },
    { { 0.f, 0.f, 0.f }, { 0.7f, 1.f, 0.f }, { 0.7f, 0.f, 1.f } },
    { { 1.f, 0.f, 0.7f }, { 0.f, 1.f, 0.7f }, { 0.f, 0.f, 0.f } },
};

bool sight_helped() { return g_accessibility.sight != 0 && g_accessibility.sight_strength > 0.f; }

// The rows of the matrix light is multiplied by: itself, and what is lost, moved. White stays white.
void set_sight(CBackend& cmd_list)
{
    Fvector4 rows[3]{ { 1.f, 0.f, 0.f, 0.f }, { 0.f, 1.f, 0.f, 0.f }, { 0.f, 0.f, 1.f, 0.f } };
    if (sight_helped())
    {
        const auto& seen = kSeen[g_accessibility.sight - 1];
        const auto& moved = kMoved[g_accessibility.sight - 1];
        for (u32 to = 0; to < 3; ++to)
        {
            for (u32 of = 0; of < 3; ++of)
            {
                float sum = 0.f;
                for (u32 k = 0; k < 3; ++k)
                    sum += moved[to][k] * ((k == of ? 1.f : 0.f) - seen[k][of]);
                rows[to][of] += sum * g_accessibility.sight_strength;
            }
        }
    }
    cmd_list.set_c("da_sight_r", rows[0]);
    cmd_list.set_c("da_sight_g", rows[1]);
    cmd_list.set_c("da_sight_b", rows[2]);
}
} // namespace

void CRenderTarget::output_pass(const ref_rt& target, ref_selement& element)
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

    RCache.set_Element(element);
    RCache.set_Geometry(g_combine);
    set_sight(RCache);
    RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

void CRenderTarget::phase_output()
{
    if (!rt_Output && !sight_helped())
        return;
    GPU_MARK(phase_output);
    if (rt_Output)
        output_pass(rt_Output, s_output->E[kToDisplay]);
    else
        copy_output(rt_Base[HW.CurrentBackBuffer]);
}

void CRenderTarget::copy_output(const ref_rt& target)
{
    GPU_MARK(copy_output);
    if (rt_Output)
    {
        output_pass(target, s_output->E[kToDisplay]);
        return;
    }
    const bool helped = sight_helped();
    if (helped && !rt_Sight)
    {
        rt_Sight.create(r2_RT_sight, Device.dwWidth, Device.dwHeight, HW.Caps.fTarget, 1);
        s_output.create("da_output");
    }
    // The back buffer may not stay bound while it is the source of the copy.
    u_setrt(RCache, Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
    HW.get_context(CHW::IMM_CTX_ID)->CopyResource((helped ? rt_Sight : target)->pSurface, rt_Base[HW.CurrentBackBuffer]->pSurface);
    if (helped)
        output_pass(target, s_output->E[kSight]);
}

const ref_rt& CRenderTarget::sdr_picture()
{
    if (!rt_Output)
        return rt_Base[HW.CurrentBackBuffer];
    GPU_MARK(sdr_picture);
    if (!rt_OutputSdr)
        rt_OutputSdr.create(r2_RT_output_sdr, Device.dwWidth, Device.dwHeight, gvk::FMT_A8R8G8B8, 1);
    output_pass(rt_OutputSdr, s_output->E[kToSdr]);
    // Whatever is drawn on the picture next finds it bound.
    u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb());
    return rt_OutputSdr;
}
} // namespace xray::render
