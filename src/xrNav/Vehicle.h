// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What goes by road, as the search of its way and its driver know it. It steers by its front wheels: where it is, is the
// place on the ground under the middle of its rear axle, and that place never goes sideways.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/FixedVector.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
// What makes a thing stop it: higher than the step it drives over and lower than its top, and ground too steep for it.
struct RoadBody
{
    float height;
    float step;
    float steepest; // cosine of the slope

    bool operator==(const RoadBody&) const = default;
};

struct Vehicle
{
    RoadBody body;
    float width, length;
    float behind; // from the rear axle to its back
    float base; // between the axles
    float turn; // the radius of its tightest arc, metres
    float wheels; // seconds they take from one side to the other
    float fastest, backwards; // metres a second
    float speeds_up, slows_down, sideways; // metres a second a second
};

// Seen from above, x to the right and z ahead. The heading grows to the left, from x to z.
struct RoadPose
{
    float x, z;
    float heading;

    float ahead_x() const { return std::cos(heading); }
    float ahead_z() const { return std::sin(heading); }
    float distance_to(const RoadPose& other) const { return std::hypot(other.x - x, other.z - z); }
};

// configs\engine\vehicle_ways.ltx.
struct VehicleHold
{
    float balls;

    void Read(const Tuning::Section& in) { in(balls, "balls"); }
};
inline const Tuning::Table<VehicleHold> g_vehicle_hold{"engine_vehicle_way_body"};

// Balls in a row along its axis that hold the body: from above it is never wider than they are.
struct VehicleBalls
{
    svector<float, 8> ahead; // of the rear axle, metres
    float radius;
};
inline VehicleBalls balls_of(const Vehicle& vehicle)
{
    VehicleBalls balls;
    const u32 count = std::clamp(u32(std::ceil(vehicle.length / vehicle.width * g_vehicle_hold->balls)), 1u, 8u);
    const float part = vehicle.length / float(count);
    for (u32 i = 0; i < count; ++i)
        balls.ahead.push_back((float(i) + .5f) * part - vehicle.behind);
    balls.radius = std::hypot(vehicle.width, part) / 2.f;
    return balls;
}

// The heading of a direction.
inline float heading_of(const Fvector& way) { return std::atan2(way.z, way.x); }

// Between two of them the short way round, -PI to PI.
inline float turned(const float from, const float to) { return std::remainder(to - from, PI_MUL_2); }
} // namespace Nav
