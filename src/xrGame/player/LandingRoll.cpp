// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/LandingRoll.h"

namespace
{
const Tuning::Table<LandingRoll> g_landing_roll{"engine_landing_roll"};
}

const LandingRoll& LandingRoll::Usual() { return *g_landing_roll; }

void LandingRoll::Read(const Tuning::Section& in)
{
    in(time, "time");
    in(damage_reduction, "damage_reduction");
    in(threshold_raise, "threshold_raise");
    in(speed_start, "speed_start");
    in(speed_end, "speed_end");
    in(yaw_sensitivity, "yaw_sensitivity");
}

void LandingRoll::Load(pcstr section)
{
    *this = Usual();
    const auto read = [section](float& value, pcstr key) { value = READ_IF_EXISTS(pSettings, r_float, section, key, value); };
    read(time, "fall_roll_time");
    read(damage_reduction, "fall_roll_damage_reduction");
    read(threshold_raise, "fall_roll_threshold_raise");
    read(speed_start, "fall_roll_speed_start");
    read(speed_end, "fall_roll_speed_end");
    read(yaw_sensitivity, "fall_roll_yaw_sensitivity");
    clamp(time, 0.3f, 3.f);
    clamp(damage_reduction, 0.f, 0.95f);
    clamp(threshold_raise, 0.f, 2.f);
    clamp(yaw_sensitivity, 0.f, 1.f);
}

float LandingRoll::HealthLost(float speed, float safe, float lethal) const
{
    const float raised = safe * (1.f + threshold_raise);
    if (speed <= raised || lethal <= safe)
        return 0.f;
    if (raised >= lethal)
        return 1.f;
    // Half way to the lethal speed a roll is worth no more than a stiff landing.
    const float way = (speed - raised) / (lethal - raised);
    return way * (1.f - damage_reduction * _max(1.f - 2.f * way, 0.f));
}
