// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a body of the solver is made of, in the engine's own terms (docs/dead-air/ENGINE_ARCHITECTURE.md, section 5).

#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/_cylinder.h"
#include "xrCore/_obb.h"
#include "xrCore/_sphere.h"

#include "xrPhysics/CollideClasses.h"
#include "xrPhysics/ContactRules.h"
#include "xrPhysics/DisablingParams.h"
#include "xrPhysics/PhysicsCommon.h"

#include <span>
#include <variant>

namespace Solver
{
// Answered by World::add, good until World::remove.
enum class BodyId : u32
{
    none = u32(-1)
};

enum class Motion : u8
{
    still, // stands and is moved by nothing
    led, // goes where it is told to, whatever is in the way
    free // moved by forces and contacts
};

// One of the forms a body consists of, in the body's frame. The height of a cylinder is its whole height.
struct Part
{
    std::variant<Fobb, Fsphere, Fcylinder> form;
    u16 material{};
    u16 bone{u16(-1)}; // what its contacts are told with
    bool told{true}; // the game hears of its contacts
};

float volume(const Part& part);

struct Mass
{
    float amount{};
    Fvector center{}; // in the body's frame
    Fmatrix33 inertia{}; // about the center, along the axes of the body

    // Spread evenly through the forms.
    static Mass of(const Part& part, float amount);
    static Mass of(std::span<const Part> parts, float amount);

    // The same with a center that is named, not found: the body turns about it.
    Mass about(const Fvector& point) const;
    // The same in the frame where its own one stands at `place`.
    Mass seen_from(const Fmatrix& place) const;

    void add(const Mass& other);
    void take(const Mass& part); // of what was added

    // The angular acceleration a torque gives and the torque it takes, along the axes of the body.
    Fvector turned_by(const Fvector& torque) const;
    Fvector torque_for(const Fvector& acceleration) const;
};

// What the air takes from a body's motion.
struct Air
{
    float linear{g_free_bodies->air}; // N by the square of the speed
    float angular{g_free_bodies->turn_air}; // N m by the angular velocity
    float linear_scale{g_free_bodies->slowed}; // the velocities are divided by these every step ...
    float angular_scale{g_free_bodies->turn_slowed};
    float linear_limit{g_free_bodies->fastest}; // ... and are never above these
    float angular_limit{g_free_bodies->fastest_turn};
};

struct BodyDesc
{
    std::span<const Part> parts; // without any the body meets nothing: something leads it
    Mass mass; // what is not free may have none
    Fmatrix place{Fidentity};
    Motion motion{Motion::free};
    CLClassBits classes{cbClassDynamic};
    CGID group{};
    SPHContactRules rules;
    Air air;
    SAllDDOParams rest{g_free_bodies_rest->usual};
    bool falls{true}; // has weight
    bool turns{true}; // else the contacts move it, and only a call turns it
    void* owner{}; // whose it is; for the caller alone
};
} // namespace Solver
