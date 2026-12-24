// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverBody.h"
#include "SolverJolt.h"

#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace Solver
{
// The parts as one shape in the body's frame, balanced about `center`. The user data of a sub-shape is its material.
JPH::ShapeRefC shape_of(std::span<const Part> parts, const Fvector& center);
} // namespace Solver
