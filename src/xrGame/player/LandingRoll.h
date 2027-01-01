// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The landing roll in numbers, the `fall_roll_*` keys of an actor's section (MODDING.md, "Landing roll"): how long it is,
// how fast it carries the body, what the landing costs with it.
#pragma once

#include "xrCore/Tuning.h"

struct LandingRoll
{
    float time{};
    float damage_reduction{};
    float threshold_raise{};
    // How the speed goes from the one to the other is the motion's (RollMotion.h).
    float speed_start{};
    float speed_end{};
    float yaw_sensitivity{};

    // What an actor's section does not say: configs\engine\body_motions.ltx.
    static const LandingRoll& Usual();
    void Read(const Tuning::Section& in);
    void Load(pcstr section);

    float MeanSpeed() const { return _max((speed_start + speed_end) * 0.5f, 0.f); }
    // The health a landing takes. `safe` and `lethal` are the speeds of the stiff one.
    float HealthLost(float speed, float safe, float lethal) const;
};
