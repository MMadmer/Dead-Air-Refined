// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/EnvironmentFrame.h"

namespace env
{
namespace
{
// The published one, the one before it and the one being filled; a fourth keeps a frame whole for whoever still reads it.
constexpr u32 frame_count = 4;
EnvironmentFrame frames[frame_count];
std::atomic<u32> current{0};
std::atomic<u32> previous{0};
u32 filled{};
Feedback renderer_feedback;
} // namespace

const EnvironmentFrame& frame() { return frames[current.load(std::memory_order_acquire)]; }

const EnvironmentFrame& previous_frame()
{
    const EnvironmentFrame& now = frame();
    return now.device_frame == Device.dwFrame ? frames[previous.load(std::memory_order_acquire)] : now;
}

EnvironmentFrame& next_frame()
{
    const u32 now = current.load(std::memory_order_relaxed);
    const u32 before = previous.load(std::memory_order_relaxed);
    do
        filled = (filled + 1) % frame_count;
    while (filled == now || filled == before);
    EnvironmentFrame& next = frames[filled];
    next = frames[now];
    next.device_frame = Device.dwFrame;
    next.shader_time = Device.clock.waves[0];
    return next;
}

void publish()
{
    const u32 now = current.load(std::memory_order_relaxed);
    if (frames[now].device_frame != frames[filled].device_frame)
        previous.store(now, std::memory_order_release);
    current.store(filled, std::memory_order_release);
}

void forget_frames()
{
    for (EnvironmentFrame& f : frames)
        f = {};
}

Feedback& feedback() { return renderer_feedback; }
} // namespace env
