// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// Which foot of a body stands and leaves a print, in snow as in bare ground (configs\engine\soft_ground.ltx).
struct StandingFoot
{
    float share, sway;

    void Read(const Tuning::Section& in)
    {
        in(share, "share");
        in(sway, "sway");
    }
};
inline const Tuning::Table<StandingFoot> g_standing_foot{"engine_standing_foot"};
