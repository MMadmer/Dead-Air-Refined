// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/stalker_animation_gait.h"

#include <algorithm>
#include <cmath>

namespace footwork
{
using namespace MonsterSpace;

namespace
{
constexpr float direction_margin = PI / 18.f;
constexpr float farthest_offset = PI * 80.f / 180.f; // from the axis of the direction

// Of a step before it and after it, where a gait may begin.
constexpr float before_step = 0.1f, after_step = 0.25f;

constexpr float turn_begins = PI * 25.f / 180.f, turn_ends = PI * 5.f / 180.f;
constexpr float turn_behind = PI * 150.f / 180.f; // what is farther may be on either side

constexpr float too_late = 0.1f; // seconds in which a step can no longer be helped

float off_axis(const float offset, const Direction direction)
{
    return _abs(angle_normalize_signed(offset + body_turn(direction)));
}
} // namespace

float body_turn(const Direction direction)
{
    switch (direction)
    {
    case eMovementDirectionBackward: return PI;
    case eMovementDirectionLeft: return PI_DIV_2;
    case eMovementDirectionRight: return -PI_DIV_2;
    default: return 0.f;
    }
}

Direction direction_by(const float offset, const Direction now)
{
    if (off_axis(offset, now) <= PI_DIV_4 + direction_margin)
        return now;
    Direction best = now;
    for (const Direction direction :
        {eMovementDirectionForward, eMovementDirectionBackward, eMovementDirectionLeft, eMovementDirectionRight})
        if (off_axis(offset, direction) < off_axis(offset, best))
            best = direction;
    return best;
}

bool is_across(const float offset, const Direction now) { return off_axis(offset, now) > farthest_offset; }

std::optional<u32> last_foot(const gait::Gait& clip, const float seconds)
{
    std::optional<u32> last;
    float least = FLT_MAX;
    for (u32 foot = 0; foot < clip.feet.size(); ++foot)
    {
        for (const float strike : clip.feet[foot].strikes)
        {
            float since = seconds - strike;
            if (since < 0.f)
            {
                if (!clip.loops)
                    continue;
                since += clip.seconds;
            }
            if (since < least)
            {
                least = since;
                last = foot;
            }
        }
    }
    return last;
}

std::optional<Span> first_step(const gait::Gait& clip, const u32 stands_on)
{
    if (stands_on >= clip.feet.size() || clip.feet[stands_on].strikes.empty() || clip.seconds <= 0.f)
        return {};
    // A turn of a loop may have several steps of a foot: they are alike.
    const xr_vector<float>& strikes = clip.feet[stands_on].strikes;
    const float strike = strikes.front(), step = clip.seconds / float(strikes.size());
    const Span span{strike - before_step * step, strike + after_step * step};
    return clip.loops ? span : Span{std::max(span.from, 0.f), std::min(span.to, clip.seconds)};
}

float seconds_to_stop(const float left, const float speed, const float falls)
{
    if (speed <= EPS_L)
        return 0.f;
    if (falls <= 0.f)
        return std::max(left, 0.f) / speed;
    const float braking = speed * speed / (2.f * falls);
    // Who is already braking comes to the stop with an even fall.
    return left <= braking ? 2.f * std::max(left, 0.f) / speed : (left - braking) / speed + speed / falls;
}

float rate_to_land(const gait::Gait& clip, const float seconds, const float arrives, const float rate)
{
    if (arrives < too_late)
        return rate;
    float best = rate, least = FLT_MAX;
    const auto consider = [&](const float until) {
        const float asks = until / arrives;
        if (const float off = _abs(asks - rate); off < least)
        {
            least = off;
            best = asks;
        }
    };
    for (const gait::Foot& foot : clip.feet)
    {
        for (const float strike : foot.strikes)
        {
            float until = strike - seconds;
            if (!clip.loops)
            {
                if (until > 0.f)
                    consider(until);
                continue;
            }
            if (clip.seconds <= EPS_L)
                continue;
            if (until <= 0.f)
                until += clip.seconds;
            for (; until <= gait::most_rate * arrives + clip.seconds; until += clip.seconds)
                consider(until);
        }
    }
    return clampr(best, gait::least_rate, gait::most_rate);
}

Side side_of_turn(const float left, const Side now)
{
    const Side side = left > 0.f ? Side::Right : Side::Left;
    if (now == side && _abs(left) > turn_ends)
        return now;
    return _abs(left) > turn_begins ? side : Side::None;
}

float keep_side(const float left, const Side now)
{
    const float side = float(now);
    return left * side < 0.f && _abs(left) > turn_behind ? left + side * PI_MUL_2 : left;
}

float turn_of_clip(const gait::Gait& clip, const float seconds)
{
    constexpr float piece = 1.f / 15.f;
    const float mean = _abs(clip.spin);
    if (clip.way.empty() || clip.seconds <= piece)
        return mean;
    const float from = std::clamp(seconds, 0.f, clip.seconds - piece);
    const float turned = angle_normalize_signed(clip.way_at(from + piece).heading - clip.way_at(from).heading);
    // Where the clip stands for a moment the body does not.
    return std::max(_abs(turned) / piece, 0.5f * mean);
}

float turn_speed(const float speed, const float left, const TurnPace& pace, const float seconds)
{
    constexpr float least = 0.3f;
    const float in_time = std::sqrt(2.f * pace.pull * _abs(left));
    return std::max(std::min({speed + pace.pull * seconds, pace.most, in_time}), least);
}
} // namespace footwork
