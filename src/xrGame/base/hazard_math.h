// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace hazard
{
// configs\engine\hazard_instruments.ltx.
struct ReadingRules
{
    float left;

    void Read(const Tuning::Section& in) { in(left, "left", 0.f, 1.f); }
};
inline const Tuning::Table<ReadingRules> g_reading{"engine_hazard_reading"};

struct ClickRules
{
    float slow_way, head_start, reach_share, near_way;
    float inside, inside_base, inside_power;

    void Read(const Tuning::Section& in)
    {
        in(slow_way, "slow_way", EPS_L);
        in(head_start, "head_start");
        in(reach_share, "reach_share");
        in(near_way, "near_way");
        in(inside, "inside");
        in(inside_base, "inside_base");
        in(inside_power, "inside_power");
    }
};
inline const Tuning::Table<ClickRules> g_clicks{"engine_hazard_clicks"};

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

// The share of a reading that is left when its source has been silent for the time.
inline float fade(float seconds) { return std::pow(g_reading->left, seconds * 60.f); }

// The time between two clicks of a detector for a zone: `shortest` where the zone's middle is, `longest` at the end of the
// detector's reach. The zone's own radius and its strength where the listener stands hurry the clicks inside it.
inline float click_period(float shortest, float longest, float distance, float radius, float reach, float power)
{
    const ClickRules& by = *g_clicks;
    float away = distance / by.slow_way - by.head_start;
    if (distance < radius + by.reach_share * reach)
        away *= by.near_way;
    if (distance < radius)
        away *= by.inside * (by.inside_base - by.inside_power * power);
    away = std::clamp(away, 0.f, 1.f);
    return shortest + (longest - shortest) * away * away;
}
}
