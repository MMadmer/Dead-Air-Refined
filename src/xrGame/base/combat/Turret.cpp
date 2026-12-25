// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/Turret.h"

namespace combat
{
Turret::Turret(const Hinge& barrel, const Hinge& tower, const Slew& slew) : m_barrel(barrel), m_tower(tower), m_slew(slew)
{
    m_to_tower.invert(tower.rest);
    Fmatrix barrel_on_tower;
    barrel_on_tower.mul_43(m_to_tower, barrel.rest);
    m_to_barrel.invert(barrel_on_tower);
}

void Turret::aim_ahead()
{
    m_wish = {};
    m_reaches = true;
}

void Turret::aim(const Fvector& target, const bool is_point)
{
    const auto there = turned_to(target, is_point);
    if (!there)
        return;
    m_wish = there->angles;
    m_reaches = there->reaches;
}

bool Turret::can_reach(const Fvector& point) const
{
    const auto there = turned_to(point, true);
    return there && there->reaches;
}

std::optional<Turret::Turned> Turret::turned_to(const Fvector& target, const bool is_point) const
{
    const auto into = [is_point](const Fmatrix& space, const Fvector& v) {
        Fvector local;
        is_point ? space.transform_tiny(local, v) : space.transform_dir(local, v);
        return local;
    };

    Fvector seen = into(m_to_tower, target);
    if (fis_zero(seen.square_magnitude()))
        return {};
    Turned there{.reaches = true};
    const auto held = [&there](const float angle, const Hinge& hinge) {
        const float free = angle_normalize_signed(angle);
        const float nearest = clampr(free, -hinge.limits.y, -hinge.limits.x);
        there.reaches &= !!fsimilar(free, nearest, EPS_L);
        return nearest;
    };
    there.angles.heading = held(-seen.getH(), m_tower);

    // The barrel sees the target from the tower that has turned to it.
    Fmatrix tower_back;
    tower_back.rotateY(-there.angles.heading);
    tower_back.transform_dir(seen);
    there.angles.pitch = held(-into(m_to_barrel, seen).getP(), m_barrel);
    return there;
}

void Turret::turn(const float dt)
{
    m_now.pitch = turned(m_now.pitch, m_wish.pitch, m_barrel, dt);
    m_now.heading = turned(m_now.heading, m_wish.heading, m_tower, dt);
}

float Turret::turned(const float angle, const float wish, const Hinge& hinge, const float dt) const
{
    // A hinge that goes all the way round takes the shorter one; any other cannot pass behind its limits.
    const bool round = hinge.limits.y - hinge.limits.x >= PI_MUL_2 - EPS_L;
    const float way = round ? angle_difference_signed(wish, angle) : wish - angle;
    const float distance = _abs(way);
    const float speed = m_slew.slowest + (m_slew.fastest - m_slew.slowest) * distance / m_slew.slack;
    float left = distance - std::min(distance, speed * dt);
    if (m_slew.slack < PI)
        left = std::min(left, m_slew.slack);
    return angle_normalize_signed(way > 0.f ? wish - left : wish + left);
}

bool Turret::on_target(const float tolerance) const
{
    return angle_difference(m_now.pitch, m_wish.pitch) <= tolerance &&
        angle_difference(m_now.heading, m_wish.heading) <= tolerance;
}

float Turret::off_target() const
{
    return acosf(clampr(m_now.direction().dotproduct(m_wish.direction()), -1.f, 1.f));
}
} // namespace combat
