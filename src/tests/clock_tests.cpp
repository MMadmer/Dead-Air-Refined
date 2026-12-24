// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The clock shaders and animations read (xrCore/FrameClock.h): waves and milliseconds stay exact after a day of play.

#include "xrCore/xrCore.h"
#include "xrCore/FrameClock.h"

#include "check.h"

#include <cmath>
#include <numbers>

namespace
{
constexpr s64 kHour = 3'600'000'000;
constexpr s64 kFrame = 6'944; // microseconds

double turn_error(const double a, const double b, const double turn)
{
    return std::fabs(std::remainder(a - b, turn));
}
} // namespace

TEST(clock, waves_stay_exact_for_a_day)
{
    FrameClock clock;
    for (s64 hour = 0; hour <= 24; ++hour)
    {
        for (s64 frame = 0; frame < 1000; ++frame)
        {
            clock.simulate(hour * kHour + frame * kFrame);
            const double t = clock.simSeconds;
            CHECK_NEAR(std::sin(double(clock.waves[0])), std::sin(t), 0.0006);
            CHECK_NEAR(std::sin(double(clock.waves[0]) * 7.85), std::sin(t * 7.85), 0.005);
            CHECK_NEAR(std::sin(double(clock.waves[1])), std::sin(t * 10.0), 0.008);
            CHECK_NEAR(std::sin(double(clock.waves[2])), std::sin(t / 10.0), 0.0001);
            CHECK_NEAR(clock.waves[3], std::sin(t), 0.000001);
        }
    }
}

TEST(clock, a_wave_begins_again_unseen)
{
    // From the last frame of a period to the first of the next: what is drawn moves on by a frame, as always.
    const s64 end = static_cast<s64>(FrameClock::kWavePeriod * 1e6);
    FrameClock before, after;
    before.simulate(end - kFrame / 2);
    after.simulate(end + kFrame / 2);
    CHECK(before.waves[0] > 14'199.f);
    CHECK(after.waves[0] < 1.f);
    const double seconds = double(kFrame) * 1e-6;
    for (const double rate : {0.05, 0.1, 1.0, 1.5, 4.9, 7.85, 12.0})
        CHECK(turn_error(after.waves[0] * rate, before.waves[0] * rate + seconds * rate, 2.0 * std::numbers::pi) < 0.0006 * rate);
    for (const double rate : {0.005, 0.01, 0.125, 0.5, 1.0, 3.0})
        CHECK(turn_error(after.waves[0] * rate, before.waves[0] * rate + seconds * rate, 1.0) < 0.0017 * rate);
}

TEST(clock, milliseconds_are_whole_ones_after_a_day)
{
    FrameClock clock;
    s64 last = 0;
    for (s64 frame = 0; frame < 100'000; ++frame)
    {
        clock.simulate(24 * kHour + frame * kFrame);
        const s64 now = clock.simUs / 1000;
        CHECK(!frame || now - last == 6 || now - last == 7);
        last = now;
    }
}
