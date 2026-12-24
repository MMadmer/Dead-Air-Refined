// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The solver of the physics: rigid bodies over the static collision of a level, stepped by the engine's jobs. What it is
// made of stays in this folder (docs/dead-air/ENGINE_ARCHITECTURE.md, section 5).

#pragma once

#include "SolverJoint.h"
#include "SolverTouch.h"

#include <memory>

namespace CDB
{
class MODEL;
}

namespace Solver
{
// Called by one thread at a time and never from inside a step. The same calls give the same bits on any number of
// threads. A question about `none` is a mistake of the caller.
class World
{
public:
    // The level belongs to the caller and outlives the world. What the world is built over may change (level_changed).
    explicit World(const CDB::MODEL& level);
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // `none` when the world is full.
    BodyId add(const BodyDesc& desc);
    void remove(BodyId id);

    // One step of `fixed_step`.
    void step();
    // What bodies whose rules say so met in the last step, in an order that is the same on any number of threads.
    std::span<const Touch> touches() const;

    // Down, in m/s2.
    void set_gravity(float gravity);
    // The triangles in the box are others now, or their materials meet otherwise: what lies there moves again.
    void level_changed(const Fbox& where);

    // The body's own frame, not its center of mass.
    Fmatrix place(BodyId id) const;
    // At once; the velocities stay. What lay on the body moves again.
    void set_place(BodyId id, const Fmatrix& place);
    // Where a led body is after the next step. One nobody leads stands.
    void lead(BodyId id, const Fmatrix& place);

    Fvector velocity(BodyId id) const; // of the center of mass
    Fvector turning(BodyId id) const;
    void set_velocity(BodyId id, const Fvector& velocity, const Fvector& turning);
    // An impulse in N s at a point of the world.
    void push(BodyId id, const Fvector& impulse, const Fvector& at);

    void set_motion(BodyId id, Motion motion);
    void set_classes(BodyId id, CLClassBits classes, CGID group);
    const SPHContactRules& rules(BodyId id) const;
    void set_rules(BodyId id, const SPHContactRules& rules);
    void set_air(BodyId id, const Air& air);

    // Joints of a body are taken away before it is. What they hold together meets all the same: the bodies of one thing
    // pass each other by their rules.
    JointId join(const JointDesc& desc);
    void unjoin(JointId id);
    // The joint holds the second body to this one from now on, where it is; the pose its angles are counted from stays.
    void rejoin(JointId id, BodyId first);
    void set_limits(JointId id, u32 axis, const JointLimits& limits);
    void set_drive(JointId id, u32 axis, const JointDrive& drive);
    // Of the second body against the first one, in the units of JointLimits.
    float position(JointId id, u32 axis) const;
    float speed(JointId id, u32 axis) const;
    // In the world: where the first body is held, and an axis of the joint.
    Fvector point(JointId id) const;
    Fvector direction(JointId id, u32 axis) const;

    // Of the last step; nothing for a body that slept through it, stands or is led.
    const Load& load(BodyId id) const;

    // False for a body at rest: it costs nothing until something touches it.
    bool awake(BodyId id) const;
    u32 awake_count() const;

private:
    struct Inside;
    std::unique_ptr<Inside> m_inside;
};
} // namespace Solver
