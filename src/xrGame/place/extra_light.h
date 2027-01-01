// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// The round light beside the light of a lamp or of an anomaly (configs\engine\extra_light.ltx).
struct ExtraLight
{
    float strength, reach;

    void Read(const Tuning::Section& in)
    {
        in(strength, "strength");
        in(reach, "reach");
    }
};
inline const Tuning::Table<ExtraLight> g_extra_light{"engine_extra_light"};
