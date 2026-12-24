// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Headings of a body on a wall or under a ceiling. What bears it is taken for level ground, and its yaw and pitch are
// those it would have there. The axes of that level follow from its "up" alone, so a heading that was saved says the
// same when it is read; and since they turn as the body goes round an edge, a heading is carried over by turned().
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/_vector3d_ext.h"

namespace BodyLevel
{
// Of level ground to those of ground with this "up", a unit: the shortest turn there. Near to upside down that turn may be
// about anything, and the body is first turned over about the axis x.
inline Fmatrix axes(const Fvector& up)
{
    constexpr float over = -.7f;
    const auto& [x, y, z] = up;
    Fmatrix level;
    level.identity();
    level.j.set(up);
    if (y > over)
    {
        const float share = 1.f / (1.f + y);
        level.i.set(1.f - x * x * share, -x, -x * z * share);
        level.k.set(-x * z * share, -z, 1.f - z * z * share);
    }
    else
    {
        const float share = 1.f / (1.f - y);
        level.i.set(1.f - x * x * share, x, -x * z * share);
        level.k.set(x * z * share, -z, z * z * share - 1.f);
    }
    return level;
}

// A direction of the world as it lies on that level, and back.
inline Fvector to_level(const Fvector& up, const Fvector& direction)
{
    const Fmatrix level = axes(up);
    return {direction.dotproduct(level.i), direction.dotproduct(level.j), direction.dotproduct(level.k)};
}

inline Fvector from_level(const Fvector& up, const Fvector& direction)
{
    Fvector result;
    axes(up).transform_dir(result, direction);
    return result;
}

// A direction carried along as "up" turns the shortest way; the two are not opposite.
inline Fvector carried(const Fvector& from_up, const Fvector& to_up, const Fvector& direction)
{
    const Fvector axis = Fvector().crossproduct(from_up, to_up);
    const Fvector across = Fvector().crossproduct(axis, direction);
    const Fvector back = Fvector().crossproduct(axis, across);
    return direction + across + back * (1.f / (1.f + from_up.dotproduct(to_up)));
}

// What is added to a heading on the one level to have the same on the other.
inline float turned(const Fvector& from_up, const Fvector& to_up)
{
    const Fvector ahead{0.f, 0.f, 1.f};
    const float heading = to_level(to_up, carried(from_up, to_up, from_level(from_up, ahead))).getH();
    return angle_normalize_signed(heading - ahead.getH());
}
} // namespace BodyLevel
