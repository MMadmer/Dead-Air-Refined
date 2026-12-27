// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a beast goes, in numbers: which of two gaits a speed is for, what a turn costs of the speed and what it does to
// the body.
#pragma once

#include "xrCore/Animation/Gait.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace beast
{
// The speeds a gait is fit for, metres a second.
struct Speeds
{
    float least{}, most{};
};

// What a clip that goes so fast covers by its rate and by the length of its steps.
inline Speeds speeds_of(const float clip)
{
    return {clip * gait::least_rate * gait::least_stride, clip * gait::most_rate * gait::most_stride};
}

// Whether the faster of two gaits is the one for a speed. The one that is asked for has its way where it is fit, and the
// one that is shown is not left for a trifle.
inline bool goes_fast(const Speeds& slow, const Speeds& fast, const float speed, const bool asks_fast,
    const std::optional<bool> shows_fast = {})
{
    constexpr float slack = 0.1f;
    const auto fit = [&](const bool of_fast) {
        const Speeds& speeds = of_fast ? fast : slow;
        const float more = shows_fast == of_fast ? slack : 0.f;
        return speeds.least * (1.f - more) <= speed && speed <= speeds.most * (1.f + more);
    };
    if (fit(asks_fast))
        return asks_fast;
    if (fit(!asks_fast))
        return !asks_fast;
    const float border = std::sqrt(std::max(slow.most, 0.f) * std::max(fast.least, 0.f));
    return speed > border * (!shows_fast ? 1.f : *shows_fast ? 1.f - slack : 1.f + slack);
}

// How much of its speed a body keeps that has yet to turn by so much to where it goes: it goes on, and never backwards
// at a run.
inline float kept_in_turn(const float angle)
{
    constexpr float ahead = PI / 6.f, aside = PI / 2.f, back = PI * 2.f / 3.f;
    constexpr float kept_aside = 0.4f, kept_back = 0.2f;
    const float away = std::abs(angle);
    if (away <= ahead)
        return 1.f;
    if (away <= aside)
        return 1.f + (kept_aside - 1.f) * (away - ahead) / (aside - ahead);
    return kept_aside + (kept_back - kept_aside) * std::min((away - aside) / (back - aside), 1.f);
}

// How many times as quickly as at its full speed a body turns: the slower it goes, the tighter.
inline float tighter(const float speed, const float full)
{
    constexpr float more = 0.6f;
    return full > EPS_L ? 1.f + more * (1.f - clampr(speed / full, 0.f, 1.f)) : 1.f;
}

// How far a body leans into its turn, radians to the side it turns to: by what the turn pulls it with against its weight.
inline float lean(const float speed, const float spin)
{
    constexpr float share = 0.35f, most = PI / 15.f, weight = 9.81f;
    return clampr(share * std::atan(speed * spin / weight), -most, most);
}
} // namespace beast
