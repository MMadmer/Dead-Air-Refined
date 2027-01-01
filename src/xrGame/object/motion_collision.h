// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// A body a motion leads against the walls (configs\engine\motion_collision.ltx).
struct MotionCollision
{
    float step, last_step, looks_ahead;
    float deepest, stops_from, stops_power;
    float let_go_speed, let_go_spin, led_speed, led_spin;
    shared_str people_root;

    void Read(const Tuning::Section& in)
    {
        in(step, "step", EPS_L);
        in(last_step, "last_step", 0.f);
        in(looks_ahead, "looks_ahead", 0.f);
        in(deepest, "deepest");
        in(stops_from, "stops_from");
        in(stops_power, "stops_power");
        in(let_go_speed, "let_go_speed");
        in(let_go_spin, "let_go_spin");
        in(led_speed, "led_speed");
        in(led_spin, "led_spin");
        in(people_root, "people_root");
    }

    float end_delta() const { return last_step * step; }
    float ahead_delta() const { return looks_ahead * step; }
};
inline const Tuning::Table<MotionCollision> g_motion_collision{"engine_motion_collision"};
