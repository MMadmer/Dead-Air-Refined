// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

#include <array>

// The doors of a car and what breaks on it (configs\engine\car_body.ltx).

struct CarDoors
{
    float thrown_open, not_opened, ends_within, push, speed;
    u32 pushed_for; // ms
    float held_open, beside, way_out;

    void Read(const Tuning::Section& in)
    {
        in(thrown_open, "thrown_open");
        in(not_opened, "not_opened");
        in(ends_within, "ends_within");
        in(push, "push");
        in(speed, "speed");
        in(pushed_for, "pushed_for");
        in(held_open, "held_open", 0.001f);
        in(beside, "beside");
        in(way_out, "way_out");
    }
};
inline const Tuning::Table<CarDoors> g_car_doors{"engine_car_doors"};

struct CarBreakage
{
    using Joint = std::array<float, 2>; // softer, damps more

    float axis_off, door_pushed;
    Joint door_joint, door_axis;
    float door_bent;
    Joint wheel_damaged, wheel_broken;

    void Read(const Tuning::Section& in)
    {
        in(axis_off, "axis_off", 0.f);
        in(door_pushed, "door_pushed", 0.001f);
        in(door_joint, "door_joint", 0.001f, 1e6f);
        in(door_axis, "door_axis", 0.001f, 1e6f);
        in(door_bent, "door_bent");
        in(wheel_damaged, "wheel_damaged", 0.001f, 1e6f);
        in(wheel_broken, "wheel_broken", 0.001f, 1e6f);
    }
};
inline const Tuning::Table<CarBreakage> g_car_breakage{"engine_car_breakage"};
