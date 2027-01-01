// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a monster lies in wait.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterAmbush
{
    float farther_than, given_up_within;
    u32 waits, steals_out;
    float there_within;
    void Read(const Tuning::Section& in)
    {
        in(farther_than, "farther_than");
        in(given_up_within, "given_up_within");
        in(waits, "waits");
        in(steals_out, "steals_out");
        in(there_within, "there_within");
    }
};
inline const Tuning::Table<MonsterAmbush> g_monster_ambush{"engine_monster_attack_ambush"};
