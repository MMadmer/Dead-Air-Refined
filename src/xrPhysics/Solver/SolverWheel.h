// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJolt.h"
#include "SolverJoint.h"

#include <Jolt/Physics/Constraints/ConstraintPart/AngleConstraintPart.h>
#include <Jolt/Physics/Constraints/ConstraintPart/AxisConstraintPart.h>
#include <Jolt/Physics/Constraints/TwoBodyConstraint.h>

namespace Solver
{
// The one joint the library has no constraint for (JointKind::wheel). The first body holds the hub: it is sprung along
// the axis it is steered about. The second body spins about an axis of its own, which leans as far from the hub's as it
// did when the two were joined.
class Wheel final : public JPH::TwoBodyConstraint
{
public:
    Wheel(JPH::Body& first, JPH::Body& second, const JointDesc& desc);
    // The same joint with another body in the place of the first one.
    Wheel(JPH::Body& first, const Wheel& other);

    void set_limits(const JointLimits& limits) { m_limits = limits; }
    void set_drive(u32 axis, const JointDrive& drive) { m_drives[axis] = drive; }
    void set_spring(const JointSpring& spring) { m_spring = spring; }

    // How far the wheel is turned to a side.
    float steered() const { return hub_now().steered; }
    JPH::Vec3 point() const { return mBody1->GetCenterOfMassTransform() * m_at_first; }
    // By the axes of JointKind::wheel, in the world.
    JPH::Vec3 direction(u32 axis) const;

    JPH::EConstraintSubType GetSubType() const override { return JPH::EConstraintSubType::User1; }
    void NotifyShapeChanged(const JPH::BodyID& body, JPH::Vec3Arg by) override;
    void ResetWarmStart() override;
    void SetupVelocityConstraint(float step) override;
    void WarmStartVelocityConstraint(float ratio) override;
    bool SolveVelocityConstraint(float step) override;
    bool SolvePositionConstraint(float step, float share) override;
    JPH::Mat44 GetConstraintToBody1Matrix() const override;
    JPH::Mat44 GetConstraintToBody2Matrix() const override;
    // Nothing writes the world of the solver down.
    JPH::Ref<JPH::ConstraintSettings> GetConstraintSettings() const override { return nullptr; }
#ifdef JPH_DEBUG_RENDERER
    void DrawConstraint(JPH::DebugRenderer*) const override {}
#endif

private:
    // Where the two bodies are, in the world.
    struct Hub
    {
        JPH::Vec3 up; // what the wheel is steered about
        JPH::Vec3 spin;
        JPH::Vec3 side; // what the wheel falls over about
        JPH::Vec3 across[2]; // the ways the hub does not give
        JPH::Vec3 arm_first; // to the wheel's middle
        JPH::Vec3 arm_second;
        JPH::Vec3 gap; // of the wheel's middle from the hub's
        float steered;
        float fallen;
    };

    JPH::Vec3 m_at_first, m_up, m_across, m_ahead; // of the first body; `ahead` is where the wheel's axis was
    JPH::Vec3 m_at_second, m_spin; // of the second one
    float m_lean; // the sine of the angle the wheel's axis makes with what it is steered across

    JointLimits m_limits;
    std::array<JointDrive, 2> m_drives;
    JointSpring m_spring;

    Hub m_hub;
    JPH::AxisConstraintPart m_held[2], m_sprung;
    JPH::AngleConstraintPart m_upright, m_stop, m_drive[2];

    Hub hub_now() const;
    // How far the wheel is past the nearer of its limits, and whether that is the lower one.
    std::pair<float, bool> past_limit(float steered) const;
    void ready_position(const Hub& hub);
    void ready_stop(const Hub& hub);
};
} // namespace Solver
