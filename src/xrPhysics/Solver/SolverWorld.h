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
// Forms put where there may be no room for them.
struct Placing
{
    std::span<const Part> parts;
    Fmatrix place{Fidentity};
    CLClassBits classes{cbClassDynamic};
    CGID group{};
    SPHContactRules rules;
};
struct Placed
{
    Fvector shift{}; // from where they were put to where they stand
    float depth{}; // how deep they still are in what holds them there
};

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
    // False once it was removed, whatever was added since.
    bool has(BodyId id) const;

    // One step of `fixed_step`.
    void step();
    // What bodies whose rules say so met in the last step, in an order that is the same on any number of threads.
    std::span<const Touch> touches() const;
    // The bodies that woke or fell asleep in the last step, or were made to since the one before it; in the order of
    // their ids, those that are still there.
    std::span<const BodyId> changed_rest() const;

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

    Fvector middle(BodyId id) const; // the center of mass
    Fvector velocity(BodyId id) const; // of the center of mass
    Fvector turning(BodyId id) const;
    Fvector velocity_at(BodyId id, const Fvector& point) const;
    void set_velocity(BodyId id, const Fvector& velocity, const Fvector& turning);
    // A body somebody carries from step to step (SolverWalker.h): where it stands and what it has for the step, `fall`
    // of it given by its own weight. Nothing beside it is woken. One that may sleep does so once it rests, together with
    // the free bodies it touches: put to rest alone it would be woken by them.
    void carry(BodyId id, const Fmatrix& place, const Fvector& velocity, const Fvector& fall, bool may_sleep);
    // An impulse in N s at a point of the world.
    void push(BodyId id, const Fvector& impulse, const Fvector& at);

    // What the next step moves a free body by, and spends: N at the center of mass and N m. The air and the ground add
    // theirs when a step is over.
    Fvector force(BodyId id) const;
    Fvector torque(BodyId id) const;
    void set_force(BodyId id, const Fvector& force, const Fvector& torque);
    void add_force(BodyId id, const Fvector& force, const Fvector& torque = {});

    // How deep the body is now in what it meets, whether that holds it or not; the bodies of its own owner aside.
    float sunk(BodyId id) const;
    // Where bodies that keep together get when they are moved by so much from where they are: they stop at what holds
    // them and slide along it. The answer is the way that is free; nothing is moved.
    Fvector free_way(std::span<const BodyId> ids, const Fvector& way) const;

    // Whether the forms of two bodies share a place, whatever their rules say.
    bool overlap(BodyId one, BodyId other) const;
    // The nearest place where the forms are held by nothing, or by what is left of `depth`. They are pushed out of
    // what they are in and never through the level.
    Placed find_place(const Placing& placing) const;

    // Other forms in the body's own frame, which stays where it is, and every point of it keeps its velocity.
    void reshape(BodyId id, std::span<const Part> parts, const Mass& mass);

    void* owner(BodyId id) const;
    float mass(BodyId id) const; // none for what stands
    Motion motion(BodyId id) const;
    void set_motion(BodyId id, Motion motion);
    void set_falls(BodyId id, bool falls);
    void set_rest(BodyId id, const SAllDDOParams& limits);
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
    // A joint that holds nothing tells of its two bodies all the same.
    void set_holding(JointId id, bool holds);
    void set_limits(JointId id, u32 axis, const JointLimits& limits);
    void set_drive(JointId id, u32 axis, const JointDrive& drive);
    void set_spring(JointId id, const JointSpring& spring); // of a wheel
    // Of the second body against the first one, in the units of JointLimits.
    float position(JointId id, u32 axis) const;
    float speed(JointId id, u32 axis) const;
    // What position() would tell of the axes the second body turns about if it stood so in the frame of the first one.
    std::array<float, JointDesc::most_axes> angles(JointId id, const Fmatrix& second) const;
    // In the world: where the first body is held, and an axis of the joint.
    Fvector point(JointId id) const;
    Fvector direction(JointId id, u32 axis) const;
    // What a ball or a hinge held the second body by in the last step, N.
    Fvector hold(JointId id) const;

    // Of the last step; nothing for a body that slept through it, stands or is led.
    const Load& load(BodyId id) const;

    // False for a body at rest: it costs nothing until something touches it.
    bool awake(BodyId id) const;
    u32 awake_count() const;
    // At once and for as long as it takes to rest anew; at once and until something touches it.
    void wake(BodyId id);
    void put_to_rest(BodyId id);

private:
    friend class Walker;
    friend class Vehicle;
    struct Inside;
    std::unique_ptr<Inside> m_inside;
};
} // namespace Solver
