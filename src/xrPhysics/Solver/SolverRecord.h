// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJoint.h"
#include "SolverJolt.h"
#include "SolverRest.h"

#include <atomic>

namespace Solver
{
// What the world knows of a body beside the library; the user data of the body points at it.
struct Record
{
    explicit Record(const BodyDesc& desc) : owner(desc.owner), rules(desc.rules), air(desc.air), rest(desc.rest) {}

    void* owner;
    SPHContactRules rules;
    Air air;
    RestTest rest;
    bool told{}; // a led body: lead was called since the last step
    bool driven{}; // its wheels turn or are to turn: it does not rest
    JPH::Vec3 fall{JPH::Vec3::sZero()}; // of a carried body: what its own weight gave it for the step
    // Something outside of the step touched the body, or it woke in one: it begins to rest anew. Set by any thread.
    std::atomic<bool> stirred{true};
    u16 joints{};

    // The motion and the forces a step began with, for what its contacts and joints did to be told from them. None: the
    // body slept.
    struct Before
    {
        JPH::Vec3 velocity{JPH::Vec3::sZero()}, turning{JPH::Vec3::sZero()};
        JPH::Vec3 force{JPH::Vec3::sZero()}, torque{JPH::Vec3::sZero()};
        float weight{}; // the share of the gravity
    };
    Before before;
    std::atomic<u32> held_at{}; // the points of contact that act in the step; counted by any thread
    Load load;

    // The ground that slows down, found by the contacts of a step. Those with the level are told of by one job alone.
    struct Ground
    {
        float hold{}; // 1 - the flotation of the material, the greatest of all touched
        Fvector normal{}; // of the first one
        bool passable{}; // the first one
    };
    Ground ground;
};

// The level is the one body without a record.
inline Record* record_of(const JPH::Body& body) { return reinterpret_cast<Record*>(body.GetUserData()); }
} // namespace Solver
