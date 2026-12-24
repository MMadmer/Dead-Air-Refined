// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a vehicle is driven along its line: how fast it may be at each place, how its wheels have to stand, and the pedals
// and the wheel that make it so. Nothing here knows what the vehicle is made of.
#pragma once

#include "RoadSearch.h"

#include "Common/world/ControlIntent.h"

namespace Nav
{
// Says of every point how fast the vehicle may be there: the wheels turn in time, it stays on the ground in the turns, and
// it stands where it goes the other way and at the end.
void set_speeds(const Vehicle& vehicle, std::span<RoadPoint> line);

struct Driving
{
    float curvature; // the arc the wheels are to be set to, to the left
    float speed; // it is to have, less than zero backwards
    float aside; // where it is, metres to the left of the line
    bool is_there; // at the end, and it stands
};

// `point` is the last one it has passed and is moved on. Its speed along itself, and the arc its wheels are set to now.
Driving drive_along(const Vehicle& vehicle, std::span<const RoadPoint> line, u32& point, const RoadPose& at, float speed,
    float curvature);

// The fastest it may be to stand within so many metres, when its driver needs a moment before he brakes.
float speed_within(const Vehicle& vehicle, float metres);

// What the driver does for it. The brake takes a vehicle that stands backwards, as it does for the player.
ControlIntent pedals(const Vehicle& vehicle, const Driving& driving, float speed);
// The arc of a wheel's place as ControlIntent says it.
float curvature_of(const Vehicle& vehicle, float steer);
} // namespace Nav
