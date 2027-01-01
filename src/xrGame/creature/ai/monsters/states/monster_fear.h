// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How monsters run away from an enemy.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterFear
{
    u32 looks_back, hit_lately, safe_after;
    float safe_beyond;
    void Read(const Tuning::Section& in)
    {
        in(looks_back, "looks_back");
        in(hit_lately, "hit_lately");
        in(safe_after, "safe_after");
        in(safe_beyond, "safe_beyond");
    }
};
inline const Tuning::Table<MonsterFear> g_monster_fear{"engine_monster_fear"};
