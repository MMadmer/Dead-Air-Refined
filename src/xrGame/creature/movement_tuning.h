// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// How creatures on their feet follow a way.
struct MovementTuning
{
    u32 no_way_rest, visits_at_once;
    float alone_within, alone_margin, way_precision, steepest, leans, off_crossing;
    float point_distance, arc_points, beyond_way, same_place, at_point, script_same_place, script_there;
    float obstacles_near, obstacles_far;
    u32 obstacles_far_after;

    void Read(const Tuning::Section& in)
    {
        in(no_way_rest, "no_way_rest");
        in(visits_at_once, "visits_at_once", 1);
        in(alone_within, "alone_within");
        in(alone_margin, "alone_margin");
        in(way_precision, "way_precision");
        in(steepest, "steepest");
        in(leans, "leans");
        in(off_crossing, "off_crossing");
        in(point_distance, "point_distance", EPS_L);
        in(arc_points, "arc_points");
        in(beyond_way, "beyond_way");
        in(same_place, "same_place");
        in(at_point, "at_point");
        in(script_same_place, "script_same_place");
        in(script_there, "script_there");
        in(obstacles_near, "obstacles_near");
        in(obstacles_far, "obstacles_far");
        in(obstacles_far_after, "obstacles_far_after");
    }
};
inline const Tuning::Table<MovementTuning> g_movement_tuning{"engine_movement"};
