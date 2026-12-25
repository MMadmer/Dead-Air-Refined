// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>
#include <cmath>

namespace hazard
{
// What the protection leaves of a hazard.
enum class Level : unsigned char
{
    None,
    Covered, // the protection holds
    Close,   // it fails by less than the instrument's threshold
    Danger,
};

inline Level judge(float power, float protection, float threshold)
{
    if (power < 1e-5f)
        return Level::None;
    if (power <= protection)
        return Level::Covered;
    return power - protection < threshold ? Level::Close : Level::Danger;
}

// The share of a reading that is left when its source has been silent for the time: a full one is gone in 0.6 s.
inline float fade(float seconds) { return std::pow(0.885f, seconds * 60.f); }

// The time between two clicks of a detector for a zone: `shortest` where the zone's middle is, `longest` at the end of the
// detector's reach. The zone's own radius and its strength where the listener stands hurry the clicks inside it.
inline float click_period(float shortest, float longest, float distance, float radius, float reach, float power)
{
    float away = distance / 5.f - 0.1f;
    if (distance < radius + 0.9f * reach)
        away *= 0.6f;
    if (distance < radius)
        away *= 0.3f * (2.5f - 2.f * power);
    away = std::clamp(away, 0.f, 1.f);
    return shortest + (longest - shortest) * away * away;
}
}
