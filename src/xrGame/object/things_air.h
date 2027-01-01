// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// The drag of the air on a thing of the level that physics moves (configs\engine\physical_things.ltx).
struct ThingsAir
{
    Fvector2 air; // of its way and of its turning

    void Read(const Tuning::Section& in) { in(air, "air"); }
};
inline const Tuning::Table<ThingsAir> g_things_air{"engine_things"};
