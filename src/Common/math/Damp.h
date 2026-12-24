// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <cmath>

// Values that go after a target along one and the same curve at any frame rate: two steps of half the time end where one
// step of the whole time does.
namespace Damp
{
// How much of a distance is left after `seconds` when half of it goes every `half_life`.
inline float left(float half_life, float seconds)
{
    return half_life > 0.f ? std::exp2(-seconds / half_life) : 0.f;
}

// The same for a rule that keeps `share` of the distance from a frame to the next at 60 frames a second.
inline float left_of_share(float share, float seconds)
{
    if (share <= 0.f)
        return 0.f;
    return share < 1.f ? std::pow(share, 60.f * seconds) : 1.f;
}

inline float follow(float value, float target, float left) { return target + (value - target) * left; }

// An offset that dies out as a critically damped spring at rest: smoothly at both ends and without passing zero.
inline void settle(float& offset, float& speed, float half_life, float seconds)
{
    if (half_life <= 0.f)
    {
        offset = speed = 0.f;
        return;
    }
    const float rate = 2.f * 0.69314718f / half_life;
    const float pull = speed + offset * rate;
    const float decay = std::exp(-rate * seconds);
    offset = decay * (offset + pull * seconds);
    speed = decay * (speed - pull * rate * seconds);
}
} // namespace Damp
