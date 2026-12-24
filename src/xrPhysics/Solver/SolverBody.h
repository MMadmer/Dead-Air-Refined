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
};

struct Mass
{
    float amount{};
    Fvector center{}; // in the body's frame
    Fmatrix33 inertia{}; // about the center, along the axes of the body

    // Spread evenly through the forms.
    static Mass of(const Part& part, float amount);
    static Mass of(std::span<const Part> parts, float amount);

    void add(const Mass& other);
    void take(const Mass& part); // of what was added
};

// What the air takes from a body's motion.
struct Air
{
    float linear{default_k_l}; // N by the square of the speed
    float angular{default_k_w}; // N m by the angular velocity
    float linear_scale{default_l_scale}; // the velocities are divided by these every step ...
    float angular_scale{default_w_scale};
    float linear_limit{default_l_limit}; // ... and are never above these
    float angular_limit{default_w_limit};
};

struct BodyDesc
{
    std::span<const Part> parts; // without any the body meets nothing: something leads it
    Mass mass;
    Fmatrix place{Fidentity};
    Motion motion{Motion::free};
    CLClassBits classes{cbClassDynamic};
    CGID group{};
    SPHContactRules rules;
    Air air;
    SAllDDOParams rest{worldDisablingParams.objects_params};
    bool falls{true}; // has weight
    bool ray_motion{}; // passes over ground that slows down, but for a liquid
    void* owner{}; // whose it is; for the caller alone
};
} // namespace Solver
