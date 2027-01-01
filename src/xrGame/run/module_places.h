// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// configs\engine\module_places.ltx
struct ModulePlaces
{
    float ground_within;
    void Read(const Tuning::Section& in) { in(ground_within, "ground_within"); }
};
inline const Tuning::Table<ModulePlaces> g_module_places{"engine_module_places"};
