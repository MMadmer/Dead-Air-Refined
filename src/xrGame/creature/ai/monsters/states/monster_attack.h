// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a monster attacks.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterAttack
{
    float retreats;
    u32 retreats_for;
    float run_attack_within, faces_within;
    u32 turns_after;
    float turns_past, turns_from;
    void Read(const Tuning::Section& in)
    {
        in(retreats, "retreats");
        in(retreats_for, "retreats_for");
        in(run_attack_within, "run_attack_within");
        in(faces_within, "faces_within");
        in(turns_after, "turns_after");
        in(turns_past, "turns_past");
        in(turns_from, "turns_from");
    }
};
inline const Tuning::Table<MonsterAttack> g_monster_attack{"engine_monster_attack"};
