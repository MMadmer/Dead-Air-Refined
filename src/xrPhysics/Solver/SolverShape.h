// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverBody.h"
#include "SolverJolt.h"

#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace Solver
{
// The user data of a sub-shape: its material and, above it, its bone. A triangle of the level has the material alone.
constexpr JPH::uint64 part_data(const Part& part)
{
    return part.material | JPH::uint64(part.bone) << 16 | JPH::uint64(part.told) << 32;
}
constexpr u16 part_material(JPH::uint64 data) { return u16(data); }
constexpr u16 part_bone(JPH::uint64 data) { return u16(data >> 16); }
constexpr bool part_told(JPH::uint64 data) { return data >> 32 & 1; }

// The parts as one shape in the body's frame, balanced about `center`.
JPH::ShapeRefC shape_of(std::span<const Part> parts, const Fvector& center);
} // namespace Solver
