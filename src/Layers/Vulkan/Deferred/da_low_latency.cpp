// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "da_low_latency.h"
#include "da_streamline.h"
#include "da_upscaler.h"

#include "Layers/Vulkan/Core/gvk_present.h"

namespace xray::render
{
namespace
{
// ---- AMD Anti-Lag ----

struct anti_lag_state
{
    u64 frame{};
    bool active{}; // the driver was told of a frame and not released since
    bool open{};   // this frame's present is still to come
} s_anti_lag;

// On the thread that performs the real present: the token is the frame's number.
void anti_lag_present(void* token, bool end)
{
    if (!end)
        gvk::AntiLagUpdate(HW.pDevice, gvk::AntiLagStage::Present, reinterpret_cast<uintptr_t>(token));
}

void anti_lag_marker(IRender::FrameMarker marker, bool on)
{
    using Marker = IRender::FrameMarker;
    if (marker == Marker::FrameStart)
    {
        if (on != s_anti_lag.active)
            Msg("* [Anti-Lag] low latency mode: %s", on ? "on" : "off");
        if (on)
            gvk::AntiLagUpdate(HW.pDevice, gvk::AntiLagStage::Input, ++s_anti_lag.frame);
        else if (s_anti_lag.active)
            gvk::AntiLagUpdate(HW.pDevice, gvk::AntiLagStage::Released, 0);
        s_anti_lag.active = s_anti_lag.open = on;
    }
    else if (marker == Marker::PresentStart && HW.m_pSwapChain && std::exchange(s_anti_lag.open, false))
        gvk::SetPresentMarker(HW.m_pSwapChain, anti_lag_present, reinterpret_cast<void*>(uintptr_t(s_anti_lag.frame)));
}

const struct da_low_latency_registrar
{
    da_low_latency_registrar()
    {
        da_upscaler_register_caps_hook([](UpscalerCaps& caps) { caps.lowlat = u32(da_low_latency_supported()); });
    }
} s_low_latency;
} // namespace

da_low_latency_support da_low_latency_supported()
{
    return da_streamline_reflex() ? da_low_latency_support::boost : da_low_latency_support::on;
}

bool da_low_latency_ours() { return ps_r__low_latency && !HW.native.antiLag && !da_streamline_reflex(); }

void da_low_latency_frame_marker(IRender::FrameMarker marker)
{
    const bool on = ps_r__low_latency != 0;
    if (marker == IRender::FrameMarker::FrameStart)
        da_streamline_low_latency(on, ps_r__low_latency == 2);
    // A device that has the AMD extension is never one Streamline runs on.
    if (HW.native.antiLag)
        anti_lag_marker(marker, on);
}
} // namespace xray::render
