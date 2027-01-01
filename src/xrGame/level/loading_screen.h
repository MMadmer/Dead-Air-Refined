// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

struct LoadingScreenRules
{
    u32 frames;

    void Read(const Tuning::Section& in) { in(frames, "frames", 1); }
};
inline const Tuning::Table<LoadingScreenRules> g_loading_screen{"engine_loading_screen"};
