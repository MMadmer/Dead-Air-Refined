// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The actions of an effect's program. An action is the parameters of its record in an action list, byte for byte, and
// is never changed; what it keeps of one effect is its State. `start` makes the state of a new effect, `place` moves
// it to where the effect is, `play` and `stop` follow the effect's, `run` does one step.
#pragma once

#include "particle_domain.h"

namespace particles
{
class Effect;
struct World;

struct Step
{
    Effect& effect;
    Sequence& random;
    const World& world;
    const float dt;
    float life{1.f}; // the age KillOld ends particles at: what TargetColor's window is a share of
};

struct Placement
{
    const Fmatrix& frame;
    const Fvector& velocity;
};

struct Action
{
    enum : u32
    {
        rotates = 1u << 1, // the action turns with the effect instead of only moving with it
        single_size = 1u << 29,
        silent = 1u << 30,
    };

    u32 flags;
    u32 type;
};

// Turns a particle's velocity away from a surface ahead.
struct Avoid : Action
{
    Domain position;
    float look_ahead, magnitude, epsilon;

    using State = Domain;
    State start() const { return position; }
    void place(State& s, const Placement& at) const { s = position.placed(at.frame); }
    void run(const State& s, Step& step) const;
};

struct Bounce : Action
{
    Domain position;
    float one_minus_friction, resilience, cutoffSqr;

    using State = Domain;
    State start() const { return position; }
    void place(State& s, const Placement& at) const { s = position.placed(at.frame); }
    void run(const State& s, Step& step) const;
};

struct CopyVertexB : Action
{
    u32 copy_pos;

    void run(Step& step) const;
};

struct Damping : Action
{
    Vector damping;
    float lowSqr, highSqr; // the speeds it works between

    void run(Step& step) const;
};

struct Explosion : Action
{
    Vector center;
    float velocity, magnitude, stdev, age, epsilon;

    struct State
    {
        Vector center;
        float age;
    };
    State start() const { return {center, age}; }
    void place(State& s, const Placement& at) const { at.frame.transform_tiny(s.center, center); }
    void play(State& s) const { s.age = 0.f; }
    void run(State& s, Step& step) const;
};

// Toward the next particle of the effect.
struct Follow : Action
{
    float magnitude, epsilon, max_radius;

    void run(Step& step) const;
};

// Every particle toward every other.
struct Gravitate : Action
{
    float magnitude, epsilon, max_radius;

    void run(Step& step) const;
};

struct Gravity : Action
{
    Vector direction;

    void run(Step& step) const;
};

struct Jet : Action
{
    Vector center;
    Domain acceleration;
    float magnitude, epsilon, max_radius;

    struct State
    {
        Vector center;
        Domain acceleration;
    };
    State start() const { return {center, acceleration}; }
    void place(State& s, const Placement& at) const
    {
        at.frame.transform_tiny(s.center, center);
        s.acceleration = acceleration.turned(at.frame);
    }
    void run(const State& s, Step& step) const;
};

struct KillOld : Action
{
    float age_limit;
    u32 kill_less_than;

    void run(Step& step) const;
};

struct MatchVelocity : Action
{
    float magnitude, epsilon, max_radius;

    void run(Step& step) const;
};

// Ages and moves the particles, and gives the ones of an effect that drifts to the wind.
struct Move : Action
{
    void run(Step& step) const;
};

struct OrbitLine : Action
{
    Vector point, axis;
    float magnitude, epsilon, max_radius;

    struct State
    {
        Vector point, axis;
    };
    State start() const { return {point, axis}; }
    void place(State& s, const Placement& at) const
    {
        at.frame.transform_tiny(s.point, point);
        at.frame.transform_dir(s.axis, axis);
    }
    void run(const State& s, Step& step) const;
};

struct OrbitPoint : Action
{
    Vector center;
    float magnitude, epsilon, max_radius;

    using State = Vector;
    State start() const { return center; }
    void place(State& s, const Placement& at) const { at.frame.transform_tiny(s, center); }
    void run(const State& s, Step& step) const;
};

struct RandomAction : Action
{
    Domain domain;

    using State = Domain;
    State start() const { return domain; }
    void place(State& s, const Placement& at) const { s = domain.turned(at.frame); }
};

struct RandomAccel : RandomAction
{
    void run(const State& s, Step& step) const;
};

struct RandomDisplace : RandomAction
{
    void run(const State& s, Step& step) const;
};

struct RandomVelocity : RandomAction
{
    void run(const State& s, Step& step) const;
};

// Brings the particles back to where CopyVertexB saw them.
struct Restore : Action
{
    float time_left;

    using State = float;
    State start() const { return time_left; }
    void run(State& s, Step& step) const;
};

struct Sink : Action
{
    u32 kill_inside;
    Domain position;

    using State = Domain;
    State start() const { return position; }
    void place(State& s, const Placement& at) const { s = position.placed(at.frame); }
    void run(const State& s, Step& step) const;
};

struct SinkVelocity : Action
{
    u32 kill_inside;
    Domain velocity;

    using State = Domain;
    State start() const { return velocity; }
    void place(State& s, const Placement& at) const { s = velocity.turned(at.frame); }
    void run(const State& s, Step& step) const;
};

struct Source : Action
{
    Domain position, velocity, rotation, size, color;
    float alpha, rate, age, age_sigma;
    Vector parent_velocity;
    float parent_motion;

    struct State
    {
        Domain position, velocity;
        Vector parent_velocity;
        u32 silent;
    };
    State start() const { return {position, velocity, parent_velocity, flags & Action::silent}; }
    void place(State& s, const Placement& at) const
    {
        s.position = position.placed(at.frame);
        s.velocity = velocity.turned(at.frame);
        s.parent_velocity = Vector(at.velocity) * parent_motion;
    }
    void play(State& s) const { s.silent = 0; }
    void stop(State& s) const { s.silent = 1; }
    void run(const State& s, Step& step) const;
};

struct SpeedLimit : Action
{
    float min_speed, max_speed;

    void run(Step& step) const;
};

struct TargetColor : Action
{
    Vector color;
    float alpha, scale;
    float from, to; // of the particle's life; an old list ends before them

    void run(Step& step) const;
};

struct TargetSize : Action
{
    Vector size, scale;

    void run(Step& step) const;
};

struct TargetRotate : Action
{
    Vector rotation;
    float scale;

    void run(Step& step) const;
};

struct TargetVelocity : Action
{
    Vector velocity;
    float scale;

    using State = Vector;
    State start() const { return velocity; }
    void place(State& s, const Placement& at) const { at.frame.transform_dir(s, velocity); }
    void run(const State& s, Step& step) const;
};

struct Vortex : Action
{
    Vector center, axis;
    float magnitude, epsilon, max_radius;

    struct State
    {
        Vector center, axis;
    };
    State start() const { return {center, axis}; }
    void place(State& s, const Placement& at) const
    {
        at.frame.transform_tiny(s.center, center);
        at.frame.transform_dir(s.axis, axis);
    }
    void run(const State& s, Step& step) const;
};

struct Turbulence : Action
{
    float frequency;
    s32 octaves;
    float magnitude, epsilon;
    Vector offset;

    using State = float; // its age
    State start() const { return 0.f; }
    void play(State& s) const { s = 0.f; }
    void run(State& s, Step& step) const;
};

// Away from a point.
struct Scatter : Action
{
    Vector center;
    float magnitude, epsilon, max_radius;

    using State = Vector;
    State start() const { return center; }
    void place(State& s, const Placement& at) const { at.frame.transform_tiny(s, center); }
    void run(const State& s, Step& step) const;
};
} // namespace particles
