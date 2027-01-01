// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// What a thing breaks into (configs\engine\physical_things.ltx).
struct BrokenThings
{
    shared_str piece;

    void Read(const Tuning::Section& in) { in(piece, "piece"); }
};
inline const Tuning::Table<BrokenThings> g_broken_things{"engine_broken_things"};
