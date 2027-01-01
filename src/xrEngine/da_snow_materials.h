// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// What a material of a level is to the snow (configs\engine\snow_ground.ltx): names in gamemtl.xr without their folder. The
// season's own lists, [snow_bake] of dead_air_x64_seasons.ltx, are asked first.
struct SDaSnowMaterials
{
    xr_string road, skip, trunk, rail, ballast;
    float rail_dilation, rail_below, rail_above;

    void Read(const Tuning::Section& in)
    {
        in(road, "road");
        in(skip, "skip");
        in(trunk, "trunk");
        in(rail, "rail");
        in(ballast, "ballast");
        in(rail_dilation, "rail_dilation", 0.f);
        in(rail_below, "rail_below");
        in(rail_above, "rail_above");
    }
};
inline const Tuning::Table<SDaSnowMaterials> g_da_snow_materials{"engine_snow_materials"};
