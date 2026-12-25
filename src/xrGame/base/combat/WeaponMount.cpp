// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/WeaponMount.h"

namespace combat
{
Fvector speed_of(const Fvector& point, const Fmatrix& before, const Fmatrix& now, const float dt)
{
    // m/s; nothing that carries a gun is faster
    constexpr float fastest = 150.f;

    Fvector from, to;
    before.transform_tiny(from, point);
    now.transform_tiny(to, point);
    const Fvector way = to.sub(from);
    if (dt <= EPS_S || way.magnitude() > fastest * dt)
        return {};
    return Fvector().div(way, dt);
}

float speed_along(const Fvector& direction, const Fvector& carried, const float speed)
{
    if (fis_zero(carried.square_magnitude()))
        return speed;
    const float along = carried.dotproduct(direction);
    const float across_sqr = carried.square_magnitude() - _sqr(along);
    return std::max(along + _sqrt(std::max(_sqr(speed) - across_sqr, 0.f)), EPS_L);
}

Fvector meeting(const Fvector& way, const Fvector& velocity, const Fvector& carried, const float speed)
{
    // Each look at it leaves of the error the share the target's speed is of the bullet's.
    constexpr u32 looks = 3;
    Fvector there = way;
    for (u32 i = 0; i < looks; ++i)
    {
        const float distance = there.magnitude();
        if (distance < EPS_L)
            break;
        const float time = distance / speed_along(Fvector().div(there, distance), carried, speed);
        there.mad(way, velocity, time);
    }
    return there;
}
} // namespace combat
