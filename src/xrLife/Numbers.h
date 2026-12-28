// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers of the life of the world. All that lasts is whole: the same save lives the same life on any count of
// threads and on every system.
#pragma once

#include "xrCore/xrCore.h"

#include <span>

namespace life
{
// Seconds of the game since the origin of the world, a midnight ten years before the game began: a past has room.
using Time = u32;
constexpr Time never = ~Time(0);
constexpr Time minute = 60, hour = 60 * minute, day = 24 * hour;
constexpr Time origin_days = 3650;

constexpr u32 day_of(const Time t) { return t / day; }
constexpr u32 second_of_day(const Time t) { return t % day; }
constexpr u32 hour_of(const Time t) { return second_of_day(t) / hour; }
constexpr Time since(const Time now, const Time then) { return now > then ? now - then : 0; }
// The next moment at which the clock shows a second of the day, later than `now`.
constexpr Time next_at(const Time now, const u32 second)
{
    const Time today = now - second_of_day(now) + second % day;
    return today > now ? today : today + day;
}

// Shares and factors are thousandths.
constexpr s32 whole = 1000;
constexpr s32 part(const s64 value, const s64 thousandths) { return s32(value * thousandths / whole); }
constexpr s32 ratio(const s64 a, const s64 b) { return b ? s32(a * whole / b) : 0; }

// What is left of a value that falls by half in `half`, without a loop at any length of time.
s32 fallen(s32 value, Time elapsed, Time half);
// The square root of a whole number, rounded down.
u32 root(u64 value);

// Straight between its points; before the first and after the last it stands.
struct Curve
{
    struct Point
    {
        s32 at = 0, value = whole;
    };
    static constexpr u32 most = 12;
    Point points[most]{};
    u32 count = 0;

    // At thousandths of whatever `at` counts.
    [[nodiscard]] s32 operator()(s64 at_thousandths) const;
};

// A row of draws that depends on what it was made of alone, so nothing is kept but a count.
class Dice
{
    u64 m_state, m_stream;

public:
    Dice(u64 seed, u32 who, u32 count);

    u32 next();
    // Below `count`, every one as likely; 0 when there is none.
    u32 below(u32 count);
    // From `least` to `most`, both among them.
    s32 between(s32 least, s32 most);
    bool chance(s32 thousandths) { return s32(below(whole)) < thousandths; }
    // An index of `weights` in proportion to them; their count when all are nothing.
    u32 among(std::span<const s32> weights);
};
} // namespace life
