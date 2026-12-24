// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverWheel.h"

#include <Jolt/Physics/Constraints/HingeConstraint.h>

namespace Solver
{
namespace
{
JPH::Vec3 to_world(const JPH::Body& body, JPH::Vec3Arg direction) { return body.GetRotation() * direction; }
JPH::Vec3 from_world(const JPH::Body& body, JPH::Vec3Arg direction)
{
    return body.GetRotation().InverseRotate(direction);
}

constexpr float any_impulse = std::numeric_limits<float>::max();
} // namespace

Wheel::Wheel(JPH::Body& first, JPH::Body& second, const JointDesc& desc)
    : TwoBodyConstraint(first, second, JPH::HingeConstraintSettings()), m_limits(desc.axes[1].limits),
      m_drives{desc.axes[0].drive, desc.axes[1].drive}, m_spring(desc.spring)
{
    const JPH::Vec3 at = to_jolt(desc.at);
    const JPH::Vec3 spin = to_jolt(desc.along).Normalized();
    const JPH::Vec3 up = to_jolt(desc.across).Normalized();
    m_at_first = first.GetInverseCenterOfMassTransform() * at;
    m_at_second = second.GetInverseCenterOfMassTransform() * at;
    m_up = from_world(first, up);
    m_across = m_up.GetNormalizedPerpendicular();
    m_ahead = from_world(first, spin);
    m_spin = from_world(second, spin);
    m_lean = std::clamp(spin.Dot(up), -1.f, 1.f);
}

Wheel::Wheel(JPH::Body& first, const Wheel& other)
    : TwoBodyConstraint(first, *other.mBody2, JPH::HingeConstraintSettings()),
      m_at_first(first.GetInverseCenterOfMassTransform() * other.point()),
      m_up(from_world(first, to_world(*other.mBody1, other.m_up))), m_across(m_up.GetNormalizedPerpendicular()),
      m_ahead(from_world(first, to_world(*other.mBody1, other.m_ahead))), m_at_second(other.m_at_second),
      m_spin(other.m_spin), m_lean(other.m_lean), m_limits(other.m_limits), m_drives(other.m_drives),
      m_spring(other.m_spring)
{
}

JPH::Vec3 Wheel::direction(u32 axis) const { return axis ? to_world(*mBody1, m_up) : to_world(*mBody2, m_spin); }

Wheel::Hub Wheel::hub_now() const
{
    Hub hub;
    hub.up = to_world(*mBody1, m_up);
    hub.spin = to_world(*mBody2, m_spin);
    hub.side = hub.up.Cross(hub.spin).NormalizedOr(hub.up.GetNormalizedPerpendicular());
    hub.across[0] = to_world(*mBody1, m_across);
    hub.across[1] = hub.up.Cross(hub.across[0]);
    const JPH::Vec3 between = JPH::Vec3(mBody2->GetCenterOfMassPosition() - mBody1->GetCenterOfMassPosition());
    hub.arm_second = to_world(*mBody2, m_at_second);
    hub.arm_first = between + hub.arm_second;
    hub.gap = hub.arm_first - to_world(*mBody1, m_at_first);
    const JPH::Vec3 ahead = to_world(*mBody1, m_ahead);
    // Both axes lean alike: what they have along `up` takes no part in the turn.
    const JPH::Vec3 flat = ahead - ahead.Dot(hub.up) * hub.up;
    hub.steered = std::atan2(flat.Cross(hub.spin).Dot(hub.up), flat.Dot(hub.spin));
    hub.fallen = std::asin(m_lean) - std::asin(std::clamp(hub.spin.Dot(hub.up), -1.f, 1.f));
    return hub;
}

std::pair<float, bool> Wheel::past_limit(float steered) const
{
    const float low = steered - m_limits.low, high = steered - m_limits.high;
    return std::abs(low) < std::abs(high) ? std::pair(low, true) : std::pair(high, false);
}

void Wheel::NotifyShapeChanged(const JPH::BodyID& body, JPH::Vec3Arg by)
{
    if (mBody1->GetID() == body)
        m_at_first -= by;
    else if (mBody2->GetID() == body)
        m_at_second -= by;
}

void Wheel::ResetWarmStart()
{
    for (JPH::AxisConstraintPart* const part : {&m_held[0], &m_held[1], &m_sprung})
        part->Deactivate();
    for (JPH::AngleConstraintPart* const part : {&m_upright, &m_stop, &m_drive[0], &m_drive[1]})
        part->Deactivate();
}

void Wheel::ready_position(const Hub& hub)
{
    for (u32 i = 0; i < 2; ++i)
        m_held[i].CalculateConstraintProperties(*mBody1, hub.arm_first, *mBody2, hub.arm_second, hub.across[i]);
    m_upright.CalculateConstraintProperties(*mBody1, *mBody2, hub.side);
}

void Wheel::ready_stop(const Hub& hub)
{
    if (hub.steered <= m_limits.low || hub.steered >= m_limits.high)
        m_stop.CalculateConstraintProperties(*mBody1, *mBody2, hub.up);
    else
        m_stop.Deactivate();
}

void Wheel::SetupVelocityConstraint(float step)
{
    m_hub = hub_now();
    ready_position(m_hub);
    ready_stop(m_hub);
    // Without either the wheel slides along the axis.
    m_sprung.CalculateConstraintPropertiesWithStiffnessAndDamping(step, *mBody1, m_hub.arm_first, *mBody2,
        m_hub.arm_second, m_hub.up, 0.f, m_hub.gap.Dot(m_hub.up), m_spring.stiffness, m_spring.damping);
    for (u32 axis = 0; axis < 2; ++axis)
    {
        if (m_drives[axis].most > 0.f)
            m_drive[axis].CalculateConstraintProperties(
                *mBody1, *mBody2, axis ? m_hub.up : m_hub.spin, -m_drives[axis].speed);
        else
            m_drive[axis].Deactivate();
    }
}

void Wheel::WarmStartVelocityConstraint(float ratio)
{
    for (JPH::AngleConstraintPart* const part : {&m_drive[0], &m_drive[1], &m_upright, &m_stop})
        part->WarmStart(*mBody1, *mBody2, ratio);
    for (u32 i = 0; i < 2; ++i)
        m_held[i].WarmStart(*mBody1, *mBody2, m_hub.across[i], ratio);
    if (m_sprung.IsActive())
        m_sprung.WarmStart(*mBody1, *mBody2, m_hub.up, ratio);
}

bool Wheel::SolveVelocityConstraint(float step)
{
    bool moved = false;
    for (u32 axis = 0; axis < 2; ++axis)
    {
        const float most = m_drives[axis].most * step;
        if (m_drive[axis].IsActive())
            moved |= m_drive[axis].SolveVelocityConstraint(
                *mBody1, *mBody2, axis ? m_hub.up : m_hub.spin, -most, most);
    }
    if (m_sprung.IsActive())
        moved |= m_sprung.SolveVelocityConstraint(*mBody1, *mBody2, m_hub.up, -any_impulse, any_impulse);
    for (u32 i = 0; i < 2; ++i)
        moved |= m_held[i].SolveVelocityConstraint(*mBody1, *mBody2, m_hub.across[i], -any_impulse, any_impulse);
    moved |= m_upright.SolveVelocityConstraint(*mBody1, *mBody2, m_hub.side, -any_impulse, any_impulse);
    if (m_stop.IsActive())
    {
        const bool stands = m_limits.low >= m_limits.high, at_low = past_limit(m_hub.steered).second;
        moved |= m_stop.SolveVelocityConstraint(*mBody1, *mBody2, m_hub.up, stands || !at_low ? -any_impulse : 0.f,
            stands || at_low ? any_impulse : 0.f);
    }
    return moved;
}

bool Wheel::SolvePositionConstraint(float, float share)
{
    const Hub hub = hub_now();
    ready_position(hub);
    bool moved = false;
    for (u32 i = 0; i < 2; ++i)
        moved |= m_held[i].SolvePositionConstraint(*mBody1, *mBody2, hub.across[i], hub.gap.Dot(hub.across[i]), share);
    moved |= m_upright.SolvePositionConstraint(*mBody1, *mBody2, hub.fallen, share);
    ready_stop(hub);
    if (m_stop.IsActive())
        moved |= m_stop.SolvePositionConstraint(*mBody1, *mBody2, past_limit(hub.steered).first, share);
    return moved;
}

JPH::Mat44 Wheel::GetConstraintToBody1Matrix() const
{
    const JPH::Vec3 side = m_up.Cross(m_ahead).NormalizedOr(m_up.GetNormalizedPerpendicular());
    return JPH::Mat44(
        JPH::Vec4(side.Cross(m_up), 0.f), JPH::Vec4(m_up, 0.f), JPH::Vec4(-side, 0.f), JPH::Vec4(m_at_first, 1.f));
}

JPH::Mat44 Wheel::GetConstraintToBody2Matrix() const
{
    const JPH::Vec3 side = m_spin.GetNormalizedPerpendicular();
    return JPH::Mat44(
        JPH::Vec4(m_spin, 0.f), JPH::Vec4(side, 0.f), JPH::Vec4(m_spin.Cross(side), 0.f), JPH::Vec4(m_at_second, 1.f));
}
} // namespace Solver
