// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What holds two bodies of the solver together (docs/dead-air/ENGINE_ARCHITECTURE.md, section 5).

#pragma once

#include "SolverBody.h"

#include <array>
#include <limits>

namespace Solver
{
// Answered by World::join, good until World::unjoin.
enum class JointId : u32
{
    none = u32(-1)
};

enum class JointKind : u8
{
    // The second body turns about the point: axis 0 is its turn about `along`, which goes with it, 1 and 2 are the
    // ways `along` itself leans, about `across` and about the third.
    ball,
    // Turns about `along` alone: axis 0.
    hinge,
    // Slides along `along`: axis 0, and turns about it: axis 1.
    slider,
    // Spins freely about `along`, which goes with it: axis 0. The first body steers it about `across`: axis 1, and
    // springs along that. It has no limits and tells no position of axis 0.
    wheel
};

// How far the second body may go from the pose the joint was made in: radians about an axis, metres along one.
// It stands at `low` when that is not below `high`, and an angle of half a turn either way is no limit.
struct JointLimits
{
    float low{}, high{};

    static constexpr JointLimits none()
    {
        return {-std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    }
};

// Brings the second body to a speed and holds it there with no more than a torque in N m, a force in N along an axis.
// At a speed of zero it is what a joint resists with.
// With a frequency it is a spring as well: it pulls the body to `goal`, all of it with no more than `most`.
struct JointDrive
{
    float speed{}, most{};
    float goal{}; // by the axes and units of JointLimits, and never beyond the limits
    float frequency{}; // Hz the spring would swing with
    float damping{1.f}; // 1: it comes to the goal and stays, less: it swings about it
    // What the spring has to turn, with all that hangs on it: kg m2 about an axis, kg along one. Without it the two
    // bodies are taken for all there is.
    float weight{};

    bool operator==(const JointDrive&) const = default;
};

// Holds a wheel where it was joined: N/m and N s/m.
struct JointSpring
{
    float stiffness{}, damping{};
};

struct JointAxis
{
    JointLimits limits;
    JointDrive drive;
};

struct JointDesc
{
    static constexpr u32 most_axes = 3;

    JointKind kind{JointKind::ball};
    BodyId first{BodyId::none}; // `none` is the world
    BodyId second{BodyId::none};
    // In the world, where the two bodies stand now. The third axis is along x across.
    Fvector at{};
    Fvector along{1.f, 0.f, 0.f};
    Fvector across{0.f, 1.f, 0.f};
    std::array<JointAxis, most_axes> axes{};
    JointSpring spring; // of a wheel
};

// What contacts and joints did to a body in a step, about its center of mass, along the axes of the world.
struct Load
{
    Fvector force{}; // N
    Fvector torque{}; // N m
    u32 holds{}; // the points it was held at: contacts and joints
};
} // namespace Solver
