// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverJoints.h"

#include <Jolt/Physics/PhysicsSystem.h>

namespace Solver
{
namespace
{
using Constraint = JPH::SixDOFConstraint;
using Axis = JPH::SixDOFConstraintSettings::EAxis;

constexpr u32 index_bits = 16;
// The library keeps an axis with equal limits at zero, whatever the limits are: one that stands elsewhere is given room.
constexpr float hair = 1.0e-4f;

bool turns(Axis axis) { return axis >= Axis::RotationX; }

Axis axis_of(JointKind kind, u32 axis)
{
    if (kind == JointKind::slider)
        return axis == 0 ? Axis::TranslationX : Axis::RotationX;
    return Axis(u32(Axis::RotationX) + axis);
}

u32 axes_of(JointKind kind)
{
    switch (kind)
    {
    case JointKind::hinge: return 1;
    case JointKind::slider: return 2;
    default: return 3;
    }
}

JointLimits limits_for(const JointLimits& limits)
{
    if (limits.low < limits.high)
        return limits;
    return fis_zero(limits.low) ? JointLimits{} : JointLimits{limits.low - hair, limits.low + hair};
}

void drive_axis(Constraint& joint, Axis axis, const JointDrive& drive)
{
    JPH::MotorSettings& motor = joint.GetMotorSettings(axis);
    JPH::Vec3 speeds = turns(axis) ? joint.GetTargetAngularVelocityCS() : joint.GetTargetVelocityCS();
    speeds.SetComponent(turns(axis) ? axis - Axis::RotationX : axis, drive.speed);
    if (turns(axis))
    {
        motor.SetTorqueLimit(drive.most);
        joint.SetTargetAngularVelocityCS(speeds);
    }
    else
    {
        motor.SetForceLimit(drive.most);
        joint.SetTargetVelocityCS(speeds);
    }
    joint.SetMotorState(axis, drive.most > 0.f ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
}

// The frame of a joint on one of its bodies, in the world.
JPH::Mat44 frame_of(const JPH::Body& body, JPH::Mat44Arg on_body) { return body.GetCenterOfMassTransform() * on_body; }
} // namespace

const Joints::Entry& Joints::entry(JointId id) const
{
    const u32 index = u32(id) & ((1u << index_bits) - 1);
    R_ASSERT2(index < m_entries.size() && m_entries[index].constraint && m_entries[index].use == u32(id) >> index_bits,
        "a joint the solver does not know");
    return m_entries[index];
}

JointId Joints::add(const JointDesc& desc, JPH::Body& first, JPH::Body& second)
{
    JPH::SixDOFConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mSwingType = JPH::ESwingType::Pyramid;
    settings.mPosition1 = settings.mPosition2 = to_jolt(desc.at);
    const JPH::Vec3 along = to_jolt(desc.along).Normalized();
    const JPH::Vec3 across = to_jolt(desc.across);
    settings.mAxisX1 = settings.mAxisX2 = along;
    settings.mAxisY1 = settings.mAxisY2 =
        (across - across.Dot(along) * along).NormalizedOr(along.GetNormalizedPerpendicular());
    for (const Axis axis : {Axis::TranslationX, Axis::TranslationY, Axis::TranslationZ, Axis::RotationX, Axis::RotationY,
             Axis::RotationZ})
        settings.MakeFixedAxis(axis);

    const u32 axes = axes_of(desc.kind);
    for (u32 axis = 0; axis < axes; ++axis)
    {
        const JointLimits limits = limits_for(desc.axes[axis].limits);
        settings.SetLimitedAxis(axis_of(desc.kind, axis), limits.low, limits.high);
    }

    if (m_free.empty())
    {
        R_ASSERT2(m_entries.size() < (1u << index_bits) - 1, "too many joints");
        m_free.push_back(u16(m_entries.size()));
        m_entries.emplace_back();
    }
    const u16 index = m_free.back();
    m_free.pop_back();
    Entry& entry = m_entries[index];
    entry.kind = desc.kind;
    entry.constraint = static_cast<Constraint*>(settings.Create(first, second));
    for (u32 axis = 0; axis < axes; ++axis)
        drive_axis(*entry.constraint, axis_of(desc.kind, axis), desc.axes[axis].drive);
    m_system.AddConstraint(entry.constraint);
    return JointId(u32(entry.use) << index_bits | index);
}

void Joints::remove(JointId id)
{
    Entry& gone = entry(id);
    m_system.RemoveConstraint(gone.constraint);
    gone.constraint = nullptr;
    ++gone.use;
    m_free.push_back(u16(u32(id)));
}

void Joints::move(JointId id, JPH::Body& first)
{
    Entry& moved = entry(id);
    const JPH::Ref<Constraint> joint = moved.constraint;
    const JPH::Ref<JPH::ConstraintSettings> kept = joint->GetConstraintSettings();
    auto& settings = static_cast<JPH::SixDOFConstraintSettings&>(*kept);
    const JPH::Mat44 frame =
        first.GetInverseCenterOfMassTransform() * frame_of(*joint->GetBody1(), joint->GetConstraintToBody1Matrix());
    settings.mPosition1 = frame.GetTranslation();
    settings.mAxisX1 = frame.GetAxisX();
    settings.mAxisY1 = frame.GetAxisY();

    m_system.RemoveConstraint(joint);
    moved.constraint = static_cast<Constraint*>(settings.Create(first, *joint->GetBody2()));
    moved.constraint->SetTargetVelocityCS(joint->GetTargetVelocityCS());
    moved.constraint->SetTargetAngularVelocityCS(joint->GetTargetAngularVelocityCS());
    for (u32 axis = 0; axis < axes_of(moved.kind); ++axis)
        moved.constraint->SetMotorState(axis_of(moved.kind, axis), joint->GetMotorState(axis_of(moved.kind, axis)));
    m_system.AddConstraint(moved.constraint);
}

void Joints::set_limits(JointId id, u32 axis, const JointLimits& asked)
{
    const Entry& set = entry(id);
    Constraint& joint = *set.constraint;
    const Axis one = axis_of(set.kind, axis);
    const Axis from = turns(one) ? Axis::RotationX : Axis::TranslationX;
    JPH::Vec3 low, high;
    for (u32 i = 0; i < 3; ++i)
    {
        low.SetComponent(i, joint.GetLimitsMin(Axis(from + i)));
        high.SetComponent(i, joint.GetLimitsMax(Axis(from + i)));
    }
    const JointLimits limits = limits_for(asked);
    low.SetComponent(one - from, limits.low);
    high.SetComponent(one - from, limits.high);
    if (turns(one))
        joint.SetRotationLimits(low, high);
    else
        joint.SetTranslationLimits(low, high);
}

void Joints::set_drive(JointId id, u32 axis, const JointDrive& drive)
{
    const Entry& set = entry(id);
    drive_axis(*set.constraint, axis_of(set.kind, axis), drive);
}

float Joints::position(JointId id, u32 axis) const
{
    const Entry& asked = entry(id);
    const Constraint& joint = *asked.constraint;
    const Axis one = axis_of(asked.kind, axis);
    if (!turns(one))
    {
        const JPH::Mat44 first = frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix());
        const JPH::Mat44 second = frame_of(*joint.GetBody2(), joint.GetConstraintToBody2Matrix());
        return (second.GetTranslation() - first.GetTranslation()).Dot(first.GetAxisX());
    }
    JPH::Quat swing, twist;
    joint.GetRotationInConstraintSpace().GetSwingTwist(swing, twist);
    const JPH::Quat turn = (one == Axis::RotationX ? twist : swing).EnsureWPositive();
    return 2.f * std::atan2(turn.GetXYZ()[one - Axis::RotationX], turn.GetW());
}

Fvector Joints::point(JointId id) const
{
    const Constraint& joint = (*this)[id];
    return to_engine(frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix()).GetTranslation());
}

Fvector Joints::direction(JointId id, u32 axis) const
{
    const Entry& asked = entry(id);
    const Constraint& joint = *asked.constraint;
    // What a body slides along is the first body's, what it turns about its own.
    const Axis one = axis_of(asked.kind, axis);
    if (!turns(one))
        return to_engine(frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix()).GetAxisX());
    return to_engine(
        frame_of(*joint.GetBody2(), joint.GetConstraintToBody2Matrix()).GetColumn3(one - Axis::RotationX));
}

float Joints::speed(JointId id, u32 axis) const
{
    const Entry& asked = entry(id);
    const Constraint& joint = *asked.constraint;
    const JPH::Body& first = *joint.GetBody1();
    const JPH::Body& second = *joint.GetBody2();
    const JPH::Vec3 way = to_jolt(direction(id, axis));
    if (turns(axis_of(asked.kind, axis)))
        return (second.GetAngularVelocity() - first.GetAngularVelocity()).Dot(way);
    const JPH::Vec3 at = frame_of(second, joint.GetConstraintToBody2Matrix()).GetTranslation();
    return (second.GetPointVelocity(at) - first.GetPointVelocity(at)).Dot(way);
}

void Joints::center_moved(const JPH::BodyID& body, JPH::Vec3Arg by)
{
    for (const Entry& entry : m_entries)
        if (entry.constraint)
            entry.constraint->NotifyShapeChanged(body, by);
}
} // namespace Solver
