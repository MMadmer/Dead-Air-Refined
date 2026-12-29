// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The landing roll in numbers, the `fall_roll_*` keys of an actor's section (MODDING.md, "Landing roll"): how long it is,
// how fast it carries the body, what the landing costs with it.
#pragma once

#include "xrCore/xrCore.h"

struct LandingRoll
{
    float time{1.2f};
    // A roll takes 43 % off the peak force of a stiff landing (Puddle and Maulder 2013, from 0.75 m).
    float damage_reduction{0.43f};
    // By how much the speed grows that a landing costs nothing at. It is a number of its own: the speed cut by the
    // reduction made a jump from a roof free.
    float threshold_raise{0.375f};
    // Metres a second. The half of their sum is the mean speed of the roll, some two metres of way; how it goes from one
    // moment to the next is the motion's (RollMotion.h).
    float speed_start{2.6f};
    float speed_end{1.f};
    float yaw_sensitivity{0.25f};

    void Load(pcstr section);

    float MeanSpeed() const { return _max((speed_start + speed_end) * 0.5f, 0.f); }
    // The health a landing takes. `safe` and `lethal` are the speeds of the stiff one.
    float HealthLost(float speed, float safe, float lethal) const;
};
