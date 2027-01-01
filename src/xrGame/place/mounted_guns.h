// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// What holds for every gun that stands on something (configs\engine\mounted_guns.ltx).
struct MountedGuns
{
    float slowest, fastest; // of its turning, radians a second
    int belt;

    void Read(const Tuning::Section& in)
    {
        in(slowest, "slowest");
        in(fastest, "fastest");
        in(belt, "belt", 1);
    }
};
inline const Tuning::Table<MountedGuns> g_mounted_guns{"engine_mounted_guns"};
