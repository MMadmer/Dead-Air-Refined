// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Jolt Physics and the engine's types in it. Included by the sources of this folder alone.
// The rows i, j, k of an Fmatrix are the columns of a Jolt matrix: both name the axes of a body in its parent.

#pragma once

#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/Body.h>

namespace Solver
{
inline JPH::Vec3 to_jolt(const Fvector& v) { return JPH::Vec3(v.x, v.y, v.z); }
inline Fvector to_engine(JPH::Vec3Arg v) { return Fvector().set(v.GetX(), v.GetY(), v.GetZ()); }

inline JPH::Quat turn_of(const Fvector& i, const Fvector& j, const Fvector& k)
{
    const JPH::Mat44 axes(
        JPH::Vec4(to_jolt(i), 0.f), JPH::Vec4(to_jolt(j), 0.f), JPH::Vec4(to_jolt(k), 0.f), JPH::Vec4(0.f, 0.f, 0.f, 1.f));
    return axes.GetQuaternion().Normalized();
}

inline Fmatrix to_engine(JPH::Vec3Arg position, JPH::QuatArg turn)
{
    const JPH::Mat44 axes = JPH::Mat44::sRotation(turn);
    Fmatrix place = Fidentity;
    place.i = to_engine(axes.GetAxisX());
    place.j = to_engine(axes.GetAxisY());
    place.k = to_engine(axes.GetAxisZ());
    place.c = to_engine(position);
    return place;
}
} // namespace Solver
