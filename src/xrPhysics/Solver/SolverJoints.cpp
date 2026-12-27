// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverJoints.h"
#include "SolverWheel.h"

#include <Jolt/Physics/Constraints/SixDOFConstraint.h>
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

Constraint& six(const JPH::Ref<JPH::TwoBodyConstraint>& joint) { return static_cast<Constraint&>(*joint); }
Wheel& wheel(const JPH::Ref<JPH::TwoBodyConstraint>& joint) { return static_cast<Wheel&>(*joint); }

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

// How far a turn goes about the axes of a joint: the twist about the first one, then the ways that one leans.
float angle_about(JPH::QuatArg turn, u32 axis)
{
    JPH::Quat swing, twist;
    turn.GetSwingTwist(swing, twist);
    const JPH::Quat part = (axis == 0 ? twist : swing).EnsureWPositive();
    return 2.f * std::atan2(part.GetXYZ()[axis], part.GetW());
}

JPH::Quat turn_by(const std::array<float, JointDesc::most_axes>& angles)
{
    constexpr float most = PI - 0.05f; // half a turn has no tangent
    const auto lean = [&](u32 axis) { return std::tan(0.5f * std::clamp(angles[axis], -most, most)); };
    return JPH::Quat(0.f, lean(1), lean(2), 1.f).Normalized() * JPH::Quat::sRotation(JPH::Vec3::sAxisX(), angles[0]);
}

JPH::SpringSettings spring_of(const JointDrive& drive)
{
    if (drive.weight <= 0.f)
        return {JPH::ESpringMode::FrequencyAndDamping, drive.frequency, drive.damping};
    const float swing = PI_MUL_2 * drive.frequency;
    return {JPH::ESpringMode::StiffnessAndDamping, drive.weight * swing * swing,
        2.f * drive.damping * drive.weight * swing};
}

void set_goal(Constraint& joint, Axis axis, float goal)
{
    if (!turns(axis))
    {
        JPH::Vec3 place = joint.GetTargetPositionCS();
        place.SetComponent(axis, goal);
        return joint.SetTargetPositionCS(place);
    }
    const JPH::Quat kept = joint.GetTargetOrientationCS();
    std::array<float, JointDesc::most_axes> angles;
    for (u32 one = 0; one < angles.size(); ++one)
        angles[one] = one == u32(axis - Axis::RotationX) ? goal : angle_about(kept, one);
    joint.SetTargetOrientationCS(turn_by(angles));
}

void drive_axis(Constraint& joint, Axis axis, const JointDrive& drive)
{
    JPH::MotorSettings& motor = joint.GetMotorSettings(axis);
    const bool springs = drive.frequency > 0.f;
    if (springs)
    {
        motor.mSpringSettings = spring_of(drive);
        set_goal(joint, axis, drive.goal);
    }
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
    const JPH::EMotorState on = springs ? JPH::EMotorState::PositionAndVelocity : JPH::EMotorState::Velocity;
    joint.SetMotorState(axis, drive.most > 0.f ? on : JPH::EMotorState::Off);
}

// The frame of a joint on one of its bodies, in the world.
JPH::Mat44 frame_of(const JPH::Body& body, JPH::Mat44Arg on_body) { return body.GetCenterOfMassTransform() * on_body; }

JPH::TwoBodyConstraint* six_of(const JointDesc& desc, JPH::Body& first, JPH::Body& second)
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

    JPH::TwoBodyConstraint* const joint = settings.Create(first, second);
    for (u32 axis = 0; axis < axes; ++axis)
        drive_axis(static_cast<Constraint&>(*joint), axis_of(desc.kind, axis), desc.axes[axis].drive);
    return joint;
}

JPH::TwoBodyConstraint* moved_six(JointKind kind, const Constraint& joint, JPH::Body& first)
{
    const JPH::Ref<JPH::ConstraintSettings> kept = joint.GetConstraintSettings();
    auto& settings = static_cast<JPH::SixDOFConstraintSettings&>(*kept);
    const JPH::Mat44 frame =
        first.GetInverseCenterOfMassTransform() * frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix());
    settings.mPosition1 = frame.GetTranslation();
    settings.mAxisX1 = frame.GetAxisX();
    settings.mAxisY1 = frame.GetAxisY();

    auto* const moved = static_cast<Constraint*>(settings.Create(first, *joint.GetBody2()));
    moved->SetTargetVelocityCS(joint.GetTargetVelocityCS());
    moved->SetTargetAngularVelocityCS(joint.GetTargetAngularVelocityCS());
    moved->SetTargetPositionCS(joint.GetTargetPositionCS());
    moved->SetTargetOrientationCS(joint.GetTargetOrientationCS());
    for (u32 axis = 0; axis < axes_of(kind); ++axis)
        moved->SetMotorState(axis_of(kind, axis), joint.GetMotorState(axis_of(kind, axis)));
    return moved;
}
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
    entry.constraint = desc.kind == JointKind::wheel ? new Wheel(first, second, desc) : six_of(desc, first, second);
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
    const JPH::Ref<JPH::TwoBodyConstraint> joint = moved.constraint;
    moved.constraint =
        moved.kind == JointKind::wheel ? new Wheel(first, wheel(joint)) : moved_six(moved.kind, six(joint), first);
    moved.constraint->SetEnabled(joint->GetEnabled());
    m_system.RemoveConstraint(joint);
    m_system.AddConstraint(moved.constraint);
}

void Joints::set_limits(JointId id, u32 axis, const JointLimits& asked)
{
    const Entry& set = entry(id);
    if (set.kind == JointKind::wheel)
        return wheel(set.constraint).set_limits(asked);
    Constraint& joint = six(set.constraint);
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
    if (set.kind == JointKind::wheel)
        wheel(set.constraint).set_drive(axis, drive);
    else
        drive_axis(six(set.constraint), axis_of(set.kind, axis), drive);
}

void Joints::set_spring(JointId id, const JointSpring& spring)
{
    const Entry& set = entry(id);
    R_ASSERT2(set.kind == JointKind::wheel, "a joint without a spring");
    wheel(set.constraint).set_spring(spring);
}

float Joints::position(JointId id, u32 axis) const
{
    const Entry& asked = entry(id);
    if (asked.kind == JointKind::wheel)
        return axis == 1 ? wheel(asked.constraint).steered() : 0.f;
    const Constraint& joint = six(asked.constraint);
    const Axis one = axis_of(asked.kind, axis);
    if (!turns(one))
    {
        const JPH::Mat44 first = frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix());
        const JPH::Mat44 second = frame_of(*joint.GetBody2(), joint.GetConstraintToBody2Matrix());
        return (second.GetTranslation() - first.GetTranslation()).Dot(first.GetAxisX());
    }
    return angle_about(joint.GetRotationInConstraintSpace(), one - Axis::RotationX);
}

std::array<float, JointDesc::most_axes> Joints::angles(JointId id, const Fmatrix& second) const
{
    const Entry& asked = entry(id);
    std::array<float, JointDesc::most_axes> angles{};
    if (asked.kind == JointKind::wheel)
        return angles;
    const JPH::TwoBodyConstraint& joint = *asked.constraint;
    const JPH::Quat turn = joint.GetConstraintToBody1Matrix().GetQuaternion().Conjugated() *
        turn_of(second.i, second.j, second.k) * joint.GetConstraintToBody2Matrix().GetQuaternion();
    for (u32 axis = 0; axis < axes_of(asked.kind); ++axis)
        if (const Axis one = axis_of(asked.kind, axis); turns(one))
            angles[axis] = angle_about(turn, one - Axis::RotationX);
    return angles;
}

Fvector Joints::point(JointId id) const
{
    const JPH::TwoBodyConstraint& joint = (*this)[id];
    return to_engine(frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix()).GetTranslation());
}

Fvector Joints::direction(JointId id, u32 axis) const
{
    const Entry& asked = entry(id);
    if (asked.kind == JointKind::wheel)
        return to_engine(wheel(asked.constraint).direction(axis));
    const JPH::TwoBodyConstraint& joint = *asked.constraint;
    // What a body slides along is the first body's, what it turns about its own.
    const Axis one = axis_of(asked.kind, axis);
    if (!turns(one))
        return to_engine(frame_of(*joint.GetBody1(), joint.GetConstraintToBody1Matrix()).GetAxisX());
    return to_engine(
        frame_of(*joint.GetBody2(), joint.GetConstraintToBody2Matrix()).GetColumn3(one - Axis::RotationX));
}

Fvector Joints::hold(JointId id) const
{
    const Entry& asked = entry(id);
    VERIFY(asked.kind == JointKind::ball || asked.kind == JointKind::hinge);
    // The impulse of a point that is held whole is along the axes of the world.
    const auto& joint = static_cast<const JPH::SixDOFConstraint&>(*asked.constraint);
    return to_engine(joint.GetTotalLambdaPosition() / fixed_step);
}

float Joints::speed(JointId id, u32 axis) const
{
    const Entry& asked = entry(id);
    const JPH::TwoBodyConstraint& joint = *asked.constraint;
    const JPH::Body& first = *joint.GetBody1();
    const JPH::Body& second = *joint.GetBody2();
    const JPH::Vec3 way = to_jolt(direction(id, axis));
    if (asked.kind == JointKind::wheel || turns(axis_of(asked.kind, axis)))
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
