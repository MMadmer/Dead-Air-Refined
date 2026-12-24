// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJolt.h"

#include <Jolt/Physics/Collision/ContactListener.h>

#include <atomic>

namespace Solver
{
// How two materials meet: their friction, whether and how they bounce, what is passed through and what slows down on
// the way. Called by the jobs of a step.
class Contacts final : public JPH::ContactListener
{
public:
    // The velocity gravity gives a body in the coming step.
    void begin_step(const Fvector& fall);

    void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact,
        JPH::ContactSettings& settings) override
    {
        meet(body1, body2, contact, settings);
    }
    void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact,
        JPH::ContactSettings& settings) override
    {
        meet(body1, body2, contact, settings);
    }

private:
    JPH::Vec3 m_fall{JPH::Vec3::sZero()};
    std::atomic<u32> m_unknown{}; // contacts of materials the library lacks

    void meet(
        const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact, JPH::ContactSettings& settings);
    float closing_speed(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact) const;
};
} // namespace Solver
