// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a monster goes for its enemy.
#pragma once

#include "xrCore/Tuning.h"

struct MonstersChase
{
    u32 shortest_repath;
    float player_jumps, turns_beyond;
    Fvector2 turns_between;
    void Read(const Tuning::Section& in)
    {
        in(shortest_repath, "shortest_repath");
        in(player_jumps, "player_jumps");
        in(turns_beyond, "turns_beyond");
        in(turns_between, "turns_between", 0.f, 180.f);
    }
};
inline const Tuning::Table<MonstersChase> g_monsters_chase{"engine_monsters_chase"};
