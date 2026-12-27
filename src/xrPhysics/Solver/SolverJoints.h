// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJoint.h"
#include "SolverJolt.h"

#include <Jolt/Physics/Constraints/TwoBodyConstraint.h>

namespace JPH
{
class PhysicsSystem;
}

namespace Solver
{
// The joints of a world. One constraint of the library serves every kind but a wheel: what a joint does not allow is an
// axis that is fixed.
class Joints
{
public:
    explicit Joints(JPH::PhysicsSystem& system) : m_system(system) {}

    JointId add(const JointDesc& desc, JPH::Body& first, JPH::Body& second);
    void remove(JointId id);
    // Another body in the place of the first one; the pose the angles are counted from stays.
    void move(JointId id, JPH::Body& first);

    JPH::TwoBodyConstraint& operator[](JointId id) const { return *entry(id).constraint; }

    void set_limits(JointId id, u32 axis, const JointLimits& limits);
    void set_drive(JointId id, u32 axis, const JointDrive& drive);
    void set_spring(JointId id, const JointSpring& spring);
    // Of the second body against the first one, by the axes and units of JointLimits.
    float position(JointId id, u32 axis) const;
    float speed(JointId id, u32 axis) const;
    // What position() would tell of the axes the second body turns about if it stood so in the frame of the first one.
    std::array<float, JointDesc::most_axes> angles(JointId id, const Fmatrix& second) const;
    Fvector point(JointId id) const;
    Fvector direction(JointId id, u32 axis) const;
    Fvector hold(JointId id) const;

    // The center of mass of a body moved by so much in its own frame.
    void center_moved(const JPH::BodyID& body, JPH::Vec3Arg by);

private:
    struct Entry
    {
        JPH::Ref<JPH::TwoBodyConstraint> constraint;
        JointKind kind{};
        u16 use{}; // tells an id of now from one of a joint that is gone
    };

    const Entry& entry(JointId id) const;
    Entry& entry(JointId id) { return const_cast<Entry&>(std::as_const(*this).entry(id)); }

    JPH::PhysicsSystem& m_system;
    xr_vector<Entry> m_entries;
    xr_vector<u16> m_free;
};
} // namespace Solver
