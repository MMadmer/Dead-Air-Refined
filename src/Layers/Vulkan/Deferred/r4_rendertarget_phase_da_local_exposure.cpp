// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The local exposure's maps (shaders/r3/da_local_exposure.h): a small picture of the frame's log luminance with its
// variance, blurred, and the mean of the whole frame followed over time. combine_2 reads them to lift a dark room and
// hold back a bright doorway in one frame; the automatic exposure keeps the frame as a whole.

#include "stdafx.h"

#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/blenders/blender_da_local_exposure.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "xrCore/Tuning.h"
#include "xrEngine/NightVision.h"
#include "xrPhoto/Look.h"

namespace xray::render
{
namespace
{
struct LocalExposureLook
{
    // The share of the way to the new mean in a second, as an exponent: slower than a flicker, quicker than the eye minds.
    float mean_rate{};

    void Read(const Tuning::Section& in) { in(mean_rate, "mean_rate", 0.f); }
};
const Tuning::Table<LocalExposureLook> g_local_exposure{"engine_local_exposure"};
} // namespace

void CRenderTarget::da_local_exposure_create()
{
    rt_da_lexp.create(*frame_memory, FrameTarget::LocalExposure);
    rt_da_lexp_temp.create(*frame_memory, FrameTarget::LocalExposureTemp);
    rt_da_lexp_mean.create(da_lexp_mean_rt, 1, 1, gvk::FMT_R16F, 1);
    CBlender_da_local_exposure blender;
    s_da_lexp.create(&blender, "r2" DELIMITER "da_local_exposure");
    m_da_lexp_frame = 0;
}

void CRenderTarget::phase_da_local_exposure()
{
    // The night vision's tube limits the picture itself: its level takes the local exposure away.
    m_da_lexp_strength = ps_r__local_exposure * (1.f - g_night_vision.Current().level);
    if (m_da_lexp_strength < 0.01f || !rt_da_lexp_mean || !rt_da_lexp_mean->pRT || !s_da_lexp)
    {
        m_da_lexp_strength = 0.f;
        return;
    }
    GPU_MARK(phase_da_local_exposure);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);
    const auto pass = [&](const ref_rt& target, u32 element, float x, float y, float z)
    {
        u_setrt(RCache, target, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
        RCache.SetViewport({0.f, 0.f, float(target->dwWidth), float(target->dwHeight), 0.f, 1.f});
        RCache.set_Element(&*s_da_lexp->E[element]);
        RCache.set_c("da_lexp_step", x, y, z, 0.f);
        u32 offset = 0;
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
        pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
        pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
        pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
        pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);
        RCache.set_Geometry(g_combine);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    };

    const float tx = 1.f / float(rt_da_lexp->dwWidth), ty = 1.f / float(rt_da_lexp->dwHeight);
    pass(rt_da_lexp, da_lexp_e_down, tx, ty, 0.f);
    pass(rt_da_lexp_temp, da_lexp_e_blur_h, tx, 0.f, 0.f);
    pass(rt_da_lexp, da_lexp_e_blur_v, 0.f, ty, 0.f);

    const bool history = m_da_lexp_frame && m_da_lexp_frame + 1 == Device.dwFrame && !da_history_reset();
    if (!history)
        RCache.ClearRT(rt_da_lexp_mean, {});
    const float passed = std::min(photo::g_look.Seconds(Device.fTimeDelta, Device.fTimeDeltaUnscaled), 0.25f);
    pass(rt_da_lexp_mean, da_lexp_e_mean, 0.f, 0.f, history ? 1.f - std::exp(-passed * g_local_exposure->mean_rate) : 1.f);

    RCache.SetViewport({0.f, 0.f, float(Device.dwRenderWidth), float(Device.dwRenderHeight), 0.f, 1.f});
    m_da_lexp_frame = Device.dwFrame;
}
} // namespace xray::render
