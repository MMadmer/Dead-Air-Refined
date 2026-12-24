// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body in the air keeps to its line and passes the others that fly. It says where to steer; how the body turns and
// how fast it goes is its own matter.
#pragma once

#include "AirSpace.h"
#include "Path.h"

namespace Nav
{
struct Flyer
{
    Fvector position;
    Fvector velocity;
    float radius;
    bool yields{true}; // it gives way as well
};

struct Aim
{
    Fvector place;
    float left; // the way by it to the end of the line
};

// The place `distance` ahead of a body on its line, nearer when something stands between them. `point` is the last point
// the body has passed and is moved on.
Aim aim_along(const AirSpace& space, PathView line, const Fvector& from, u32& point, float distance);

// The place to steer at instead of `aim`, as far away, so as to meet none of the others in the next seconds. The aim
// itself when nobody is in the way.
Fvector evade(const AirSpace& space, const Flyer& self, const Fvector& aim, std::span<const Flyer> others);
} // namespace Nav
