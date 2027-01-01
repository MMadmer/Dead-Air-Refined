// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How rats live.
#pragma once

#include "xrCore/Tuning.h"

struct RatRules
{
    u32 goes_on_for, turns_back_every;
    float turn_speed, faces_within;
    Ivector2 stays_at_point, voice_every;
    float nearest_bite, food_bitten, pack_within, pack_apart;
    u32 attacks_on_for, no_way_for, flees_for;
    float goal_step;
    void Read(const Tuning::Section& in)
    {
        in(goes_on_for, "goes_on_for");
        in(turns_back_every, "turns_back_every");
        in(turn_speed, "turn_speed");
        in(faces_within, "faces_within");
        in(stays_at_point, "stays_at_point", 0, 100000000);
        in(voice_every, "voice_every", 0, 100000000);
        in(nearest_bite, "nearest_bite");
        in(food_bitten, "food_bitten", 0.001f, 100000.f);
        in(pack_within, "pack_within");
        in(pack_apart, "pack_apart");
        in(attacks_on_for, "attacks_on_for");
        in(no_way_for, "no_way_for");
        in(flees_for, "flees_for");
        in(goal_step, "goal_step");
    }
};
inline const Tuning::Table<RatRules> g_rat{"engine_rat"};
