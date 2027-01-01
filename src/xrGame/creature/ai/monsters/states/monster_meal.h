// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How monsters eat the dead.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterMeal
{
    u32 not_hungry_for, looks_it_over, eats_for;
    float reach_slack;
    u32 rests;
    float walks_away;
    Fvector2 walks_away_hides;
    float walks_away_search, dragged_within, dragged_no_farther;
    void Read(const Tuning::Section& in)
    {
        in(not_hungry_for, "not_hungry_for");
        in(looks_it_over, "looks_it_over");
        in(eats_for, "eats_for");
        in(reach_slack, "reach_slack");
        in(rests, "rests");
        in(walks_away, "walks_away");
        in(walks_away_hides, "walks_away_hides", 0.f, 10000.f);
        in(walks_away_search, "walks_away_search");
        in(dragged_within, "dragged_within");
        in(dragged_no_farther, "dragged_no_farther");
    }
};
inline const Tuning::Table<MonsterMeal> g_monster_meal{"engine_monster_meal"};

struct PackMeal
{
    u32 looks_it_over, rests;
    float leader_within;
    void Read(const Tuning::Section& in)
    {
        in(looks_it_over, "looks_it_over");
        in(rests, "rests");
        in(leader_within, "leader_within");
    }
};
inline const Tuning::Table<PackMeal> g_pack_meal{"engine_monster_meal_pack"};
