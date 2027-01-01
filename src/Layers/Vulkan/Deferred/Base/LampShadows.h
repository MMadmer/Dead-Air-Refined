// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shadows of the lamps (r2_R_calculate.cpp, r2_R_render.cpp, r2_R_lights.cpp): which lamps have them and how their maps
// are drawn.

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
// configs\engine\lamp_shadows.ltx
struct LampShadows
{
    float behind, keeps, keeps_range;
    float grass_reach;
    // Where the slope-scaled bias stops. Unclamped, a wall the lamp saw edge-on - a flashlight lying on the floor beside it -
    // was pushed back by a metre and more in the map, and the ground behind it took the light through the wall.
    float bias_most;

    void Read(const Tuning::Section& in)
    {
        in(behind, "behind", 0.f);
        in(keeps, "keeps");
        in(keeps_range, "keeps_range");
        in(grass_reach, "grass_reach", 0.f);
        in(bias_most, "bias_most", 0.f);
    }
};
inline const Tuning::Table<LampShadows> g_lamp_shadows{"engine_lamp_shadows"};
} // namespace xray::render
