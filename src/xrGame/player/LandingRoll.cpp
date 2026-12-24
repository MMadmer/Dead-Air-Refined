// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/LandingRoll.h"

void LandingRoll::Load(pcstr section)
{
    *this = {};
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
    return (1.f - damage_reduction) * (speed - raised) / (lethal - safe);
}
