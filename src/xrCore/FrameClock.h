// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xr_types.h"

#include <cmath>
#include <numbers>

// The times of a frame as a simulation takes them: a pause holds them, the time factor scales them.
struct FrameTimes
{
    float fTimeDelta{};
    float fTimeGlobal{};
    u32 dwTimeDelta{};
    u32 dwTimeGlobal{};
};

// The time of a frame, read once at its beginning, so that all of a frame sees one moment.
struct FrameClock
{
    s64 simUs{}; // microseconds of the world since the start: a pause holds them, the time factor scales them
    s64 realUs{}; // microseconds of the computer, without those the window was inactive
    double simSeconds{};

    // What waves and scrolling textures take: t, 10 t, t / 10 and sin t. A float of seconds has steps of 4 ms after nine
    // hours, so t begins again every four: after 226 whole turns of sin(t / 10) that are 14,200 seconds to a millisecond.
    // sin(k t) passes it unseen when 2260 k is a whole number, as for every multiple of 0.05 radians a second, and a
    // texture that moves by v lengths a second when 14200 v is, as for every multiple of 0.005.
    static constexpr double kWavePeriod = 4520.0 * std::numbers::pi;
    float waves[4]{};

    void simulate(const s64 us) noexcept
    {
        simUs = us;
        simSeconds = static_cast<double>(us) * 1e-6;
        const double t = std::fmod(simSeconds, kWavePeriod);
        waves[0] = static_cast<float>(t);
        waves[1] = static_cast<float>(t * 10.0);
        waves[2] = static_cast<float>(t / 10.0);
        waves[3] = static_cast<float>(std::sin(t));
    }
};
