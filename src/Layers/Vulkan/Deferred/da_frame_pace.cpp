// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "da_frame_pace.h"
#include "LateStart.h"

#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Core/gvk_present.h"
#include "xrCore/Cpu.h"
#include "xrCore/Hitches.h"
#include "xrEngine/IGame_Persistent.h"

#include <chrono>
#include <utility>

namespace xray::render
{
namespace
{
// Main thread only. In ticks of the performance counter.
struct
{
    u64 start{}, present{}, waited{};
    std::chrono::nanoseconds before_input{};
    bool rendered{};
    LateStart late;
} s_pace;

void wait_for_card()
{
    const u64 from = CPU::QPC();
    RImplementation.q_sync_point.Wait(ps_r2_wait_sleep, ps_r2_wait_timeout);
    s_pace.waited += CPU::QPC() - from;
}
} // namespace

void da_frame_pace_marker(const IRender::FrameMarker marker)
{
    switch (marker)
    {
    case IRender::FrameMarker::FrameStart:
        s_pace.start = CPU::QPC();
        s_pace.present = s_pace.waited = 0;
        s_pace.rendered = false;
        break;
    case IRender::FrameMarker::PresentStart:
        s_pace.present = CPU::QPC();
        break;
    case IRender::FrameMarker::PresentEnd:
        if (const u64 present = std::exchange(s_pace.present, 0))
            s_pace.waited += CPU::QPC() - present;
        s_pace.rendered = true;
        break;
    default:
        break;
    }
}

void da_frame_pace_start()
{
    s_pace.waited += CPU::QPC() - s_pace.start;
    s_pace.before_input = {};
    if (!s_pace.late.on())
        return;
    const auto from = std::chrono::steady_clock::now();
    wait_for_card();
    s_pace.before_input = std::chrono::steady_clock::now() - from;
}

void da_frame_pace_limit(CStatTimer& waits)
{
    waits.Begin();
    wait_for_card();
    waits.End();
    waits.accum += std::exchange(s_pace.before_input, {});
}

void da_frame_pace_done()
{
    const u64 now = CPU::QPC();
    const u64 start = std::exchange(s_pace.start, 0);
    if (!start || start > now || !s_pace.rendered || Device.dwPrecacheFrame || !GpuTimers.valid() || Device.Paused() ||
        !g_pGamePersistent || g_pGamePersistent->MainMenuActiveOrLevelNotExist())
    {
        s_pace.late.reset();
        return;
    }

    const double to_ms = 1000.0 / double(CPU::qpc_freq);
    // What the main thread worked, what the card did (no more than the whole), and the whole from the frame's start to
    // the engine's limiter.
    const u64 span = now - start;
    const float whole = float(double(span) * to_ms);
    const float cpu = float(double(span - std::min(s_pace.waited, span)) * to_ms);
    const float gpu = std::min(GpuTimers.ms(CGpuTimers::Frame), whole);
    const float tail = float(double(gvk::FrameTail(HW.pDevice)) * 1e-6);
    s_pace.late.frame(cpu, tail, gpu);

    if (ps_r__gpu_log > 0 && Device.dwFrame % u32(ps_r__gpu_log) == 0)
        Msg("* [pace] cpu=%.3f tail=%.3f gpu=%.3f frame=%.3f ms late=%d", cpu, tail, gpu, whole, s_pace.late.on());
}
} // namespace xray::render
