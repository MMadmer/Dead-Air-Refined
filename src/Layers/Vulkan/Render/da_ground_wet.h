// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The wetness of the ground on the video card (docs/dead-air/WEATHER.md, "The ground"): the cells the engine works
// (env/GroundWater.h) as a texture every pass reads by the place (da_wet_at of r3\da_wetness.h), and the clouds' cells
// about the eye for the rain in the haze (r3\da_haze.cs). A texture is written when what it holds has changed.
#pragma once

#include "xrEngine/env/GroundWater.h"

namespace xray::render
{
class CBackend;

// s_da_ground_wet of every pass (CBlender_Compile::SetMapping) and s_da_rain_map of the haze.
inline constexpr pcstr da_ground_wet_rt = "$user$da_ground_wet";
inline constexpr pcstr da_rain_map_rt = "$user$da_rain_map";

// The ground as the frame shows it, by the preset (r__puddles).
struct GroundShown
{
    env::GroundWet eye; // where the camera is
    env::GroundWet most; // of each number in the level
    Fvector4 grid{}; // da_wet_grid of r3\da_wetness.h
    bool gaps{}; // the rain has gaps and the haze has the map of them
};
const GroundShown& da_ground_shown();
// The same at a place of the world.
env::GroundWet da_ground_wet_at(const Fvector& place);

void da_ground_wet_level_load();
// CRender::Render, immediate context, ahead of the haze and of every view.
void da_ground_wet_run(CBackend& cmd);
void da_ground_wet_destroy();
} // namespace xray::render
