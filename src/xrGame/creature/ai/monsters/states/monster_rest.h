// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How monsters rest.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterRest
{
    u32 lies, strolls;
    Fvector2 close_cover;
    u32 looks_out;
    void Read(const Tuning::Section& in)
    {
        in(lies, "lies");
        in(strolls, "strolls");
        in(close_cover, "close_cover", 0.f, 10000.f);
        in(looks_out, "looks_out");
    }
};
inline const Tuning::Table<MonsterRest> g_monster_rest{"engine_monster_rest"};
