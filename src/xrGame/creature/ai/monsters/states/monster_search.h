// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How monsters look for an enemy they lost.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterSearch
{
    float runs_past;
    u32 threatens_for, looks_around, turns;
    float turn;
    Fvector2 distance;
    void Read(const Tuning::Section& in)
    {
        in(runs_past, "runs_past");
        in(threatens_for, "threatens_for");
        in(looks_around, "looks_around");
        in(turns, "turns", 0, 100);
        in(turn, "turn");
        in(distance, "distance", 0.f, 10000.f);
    }
};
inline const Tuning::Table<MonsterSearch> g_monster_search{"engine_monster_search"};
