// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

struct LevelParticles
{
    float lift;

    void Read(const Tuning::Section& in) { in(lift, "lift"); }
};
inline const Tuning::Table<LevelParticles> g_level_particles{"engine_level_particles"};
