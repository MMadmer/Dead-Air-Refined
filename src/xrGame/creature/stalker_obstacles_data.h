// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// What a stalker does about what stands on his way (configs\engine\stalker_movement.ltx).
struct StalkerObstaclesData
{
    u32 tries, rests_for, looks_again_after; // times, ms, ms
    u32 points_tried;
    float left_behind, known_within, checks_each; // metres

    void Read(const Tuning::Section& in)
    {
        in(tries, "tries", 1);
        in(rests_for, "rests_for");
        in(looks_again_after, "looks_again_after");
        in(points_tried, "points_tried");
        in(left_behind, "left_behind");
        in(known_within, "known_within");
        in(checks_each, "checks_each", EPS_L);
    }
};
inline const Tuning::Table<StalkerObstaclesData> g_stalker_obstacles{"engine_stalker_obstacles"};
