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

EnvironmentFrame::DirectLight EnvironmentFrame::KeyLight() const
{
    if (!lightning.active)
        return {weather.sun_dir, weather.sun_color};
    return {Fvector3().invert(lightning.direction), Fvector3().add(weather.sun_color, lightning.sun)};
}

Fvector EnvironmentFrame::AirAt(const Fvector& pos, float height_above_ground) const
{
    return WindAt(pos, height_above_ground).add(wind.TouchPushAt(pos));
}

Fvector EnvironmentFrame::WindAt(const Fvector& pos, float height_above_ground) const
{
    const float sky = openness.Sky(pos);
    Fvector air = wind.StirAt(pos, sky);
    if (const float exposure = openness.Wind(pos, wind.dir, sky); exposure > 0.f)
        air.mad(wind.BreezeAt(pos, height_above_ground), exposure);
    return air;
}

Fvector EnvironmentFrame::StirAt(const Fvector& pos) const
{
    if (!wind.sources.Reaches(pos))
        return {0.f, 0.f, 0.f};
    return wind.StirAt(pos, openness.Sky(pos));
}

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
    {
        f = {};
        f.weather = NoWeather();
        f.wind = StillAir();
        f.water = StillWater();
    }
}

Feedback& feedback() { return renderer_feedback; }
} // namespace env
