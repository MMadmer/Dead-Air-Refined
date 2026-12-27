// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Prints in soft ground without snow (docs/dead-air/SNOW.md, "Prints in soft ground"): the second mode of the snow's trail
// maps. What pressed the ground (xrEngine/env/GroundPrints.h) is stamped into maps of their own round the camera, wet
// ground closes over it, and the terrain's shaders read the height and the slopes of what is left (r3\da_prints.h). The
// maps exist while there is a print to hold.
#pragma once

namespace xray::render
{
class CBackend;

// The ground of a place as the rain left it, 0..1 (da_ground_wet.h).
struct GroundRain
{
    float soak;     // what the ground has taken up
    float standing; // what stands on it
};
GroundRain da_rain_in_ground(const Fvector& place);

void da_prints_level_load();
void da_prints_level_unload();
// Another game goes on over the same level.
void da_prints_forget();
// Main thread, once per frame before Calculate(), as the snow's: the maps' places and the constants.
void da_prints_frame_publish();
// Immediate context, before the G-buffer.
void da_prints_frame_prepare(CBackend& cmd_list);
void da_prints_apply_preset(u32 preset);
void da_prints_destroy();
void da_prints_stats(); // r__snow_stats

// The constants of r3\da_prints.h.
Fvector4 da_prints_xf();
Fvector4 da_prints_look();
} // namespace xray::render
