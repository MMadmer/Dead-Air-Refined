// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "da_frame_pace.h"
#include "LateStart.h"
#include "da_low_latency.h"

#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Core/gvk_present.h"
#include "xrCore/Cpu.h"
#include "xrCore/Hitches.h"
#include "xrCore/Platform/Thread.h"
#include "xrEngine/IGame_Persistent.h"

#include <chrono>
#include <utility>

namespace xray::render
{
namespace
{
// Main thread only.
struct
{
    u64 start{}, drawing{}; // in ticks of the performance counter
    u64 drew{}, drew_before{};
    std::chrono::nanoseconds before_input{};
    bool rendered{};
    LateStart late;
} s_pace;

void wait_for_card() { RImplementation.q_sync_point.Wait(ps_r2_wait_sleep, ps_r2_wait_timeout); }
} // namespace

void da_frame_pace_marker(const IRender::FrameMarker marker)
{
    switch (marker)
    {
    case IRender::FrameMarker::FrameStart:
        s_pace.start = CPU::QPC();
        s_pace.rendered = false;
        break;
    case IRender::FrameMarker::PresentStart:
        s_pace.drew_before = std::exchange(s_pace.drew, s_pace.drawing ? CPU::QPC() - s_pace.drawing : 0);
        s_pace.drawing = 0;
        break;
    case IRender::FrameMarker::PresentEnd: s_pace.rendered = true; break;
    default:
        break;
    }
}

void da_frame_pace_start()
{
    s_pace.before_input = {};
    if (!s_pace.late.on())
        return;
    const auto from = std::chrono::steady_clock::now();
    wait_for_card();
    // A card that was waited for began with the last frame this moment. (One that was not has less of it left by a time
    // nobody knows, and generated frames have a pace of their own.)
    constexpr auto KnownToWait = std::chrono::microseconds(50);
    const float hold = s_pace.late.hold();
    if (hold > 0.f && da_low_latency_ours() && Device.dwFramesPerRender <= 1 &&
        std::chrono::steady_clock::now() - from > KnownToWait)
        Platform::sleep_finely(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::duration<float, std::milli>(hold)));
    s_pace.before_input = std::chrono::steady_clock::now() - from;
}

void da_frame_pace_limit(CStatTimer& waits)
{
    waits.Begin();
    wait_for_card();
    waits.End();
    s_pace.drawing = CPU::QPC();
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
    // the engine's limiter. Every wait for the card or for the thread that feeds it is left out, wherever in the frame it
    // is: one that passed for work kept the late start off.
    const float whole = float(double(now - start) * to_ms);
    const float cpu = std::max(whole - float(double(Hitches::waited(Hitches::For::Graphics)) * 1e-6), 0.f);
    const float gpu = std::min(GpuTimers.ms(CGpuTimers::Frame), whole);
    const float tail = float(double(gvk::FrameTail(HW.pDevice, s_pace.drew_before)) * 1e-6);
    s_pace.late.frame(cpu, tail, gpu);

    if (ps_r__gpu_log > 0 && Device.dwFrame % u32(ps_r__gpu_log) == 0)
        Msg("* [pace] cpu=%.3f tail=%.3f gpu=%.3f frame=%.3f ms late=%d hold=%.3f", cpu, tail, gpu, whole, s_pace.late.on(),
            da_low_latency_ours() ? s_pace.late.hold() : 0.f);
}
} // namespace xray::render
