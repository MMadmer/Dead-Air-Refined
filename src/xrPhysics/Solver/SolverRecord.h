// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverBody.h"
#include "SolverJolt.h"
#include "SolverRest.h"

#include <atomic>

namespace Solver
{
// What the world knows of a body beside the library; the user data of the body points at it.
struct Record
{
    explicit Record(const BodyDesc& desc)
        : rules(desc.rules), air(desc.air), rest(desc.rest), ray_motion(desc.ray_motion)
    {
    }

    SPHContactRules rules;
    Air air;
    RestTest rest;
    bool ray_motion;
    bool told{}; // a led body: lead was called since the last step
    // Something outside of the step touched the body, or it woke in one: it begins to rest anew. Set by any thread.
    std::atomic<bool> stirred{true};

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
