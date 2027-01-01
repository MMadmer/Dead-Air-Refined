// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whom a monster knows of without seeing him.
#pragma once

#include "xrCore/Tuning.h"

struct MonstersFeeling
{
    float just_hit, at_hand, made_sound, bullet_beside;
    void Read(const Tuning::Section& in)
    {
        in(just_hit, "just_hit");
        in(at_hand, "at_hand");
        in(made_sound, "made_sound");
        in(bullet_beside, "bullet_beside");
    }
};
inline const Tuning::Table<MonstersFeeling> g_monsters_feeling{"engine_monsters_feeling"};
