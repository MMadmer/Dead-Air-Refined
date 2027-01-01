// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// The times of a person's movements with what he has in his hands, in milliseconds.
struct WeaponHandling
{
    u32 aiming, between_bursts, throw_begins, throw_ready, throw_time;
    std::array<float, 3> throw_far; // metres
    std::array<u32, 3> throw_far_time;

    void Read(const Tuning::Section& in)
    {
        in(aiming, "aiming");
        in(between_bursts, "between_bursts");
        in(throw_begins, "throw_begins");
        in(throw_ready, "throw_ready");
        in(throw_far, "throw_far");
        in(throw_far_time, "throw_far_time");
        in(throw_time, "throw_time");
    }
};
inline const Tuning::Table<WeaponHandling> g_weapon_handling{"engine_weapon_handling"};
