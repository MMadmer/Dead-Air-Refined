// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJolt.h"
#include "SolverRecord.h"
#include "SolverTouch.h"

#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/GroupFilter.h>

#include "xrCommon/xr_smart_pointers.h"

#include <atomic>
#include <tuple>

namespace Solver
{
using Records = xr_vector<xr_unique_ptr<Record>>; // by the index of the body

// The bodies that pass each other by, asked before their shapes are. The group of a body is its index; the level has none.
class PassedBy final : public JPH::GroupFilter
{
public:
    explicit PassedBy(const Records& records) : m_records(records) { SetEmbedded(); }

    bool CanCollide(const JPH::CollisionGroup& group1, const JPH::CollisionGroup& group2) const override;

private:
    const Records& m_records;
};

// How two shapes meet: their friction, whether and how they bounce, what is passed through, what slows down on the way
// and what the game hears of it. Called by the jobs of a step, which read the bodies and change none.
class Contacts final : public JPH::ContactListener
{
public:
    // No more than `most` points are told of a step.
    explicit Contacts(u32 most);

    // The velocity gravity gives a body in the coming step.
    void begin_step(const Fvector& fall);
    // Puts what the jobs have told in an order that does not depend on them. The answer: the points there was no room for.
    u32 end_step();

    std::span<const Touch> touches() const { return m_touches; }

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
    // One of the two bodies of a contact.
    struct Met
    {
        const JPH::Body& body;
        Record* record; // none for the level
        JPH::SubShapeID part;
        u16 material;
        u16 bone;
        bool told; // the game may hear of what the shape meets

        Met(const JPH::Body& of, const JPH::SubShapeID& at);
    };
    // Where a told point belongs among the others.
    struct Place
    {
        u64 bodies;
        u64 parts;
        u32 call; // the place of the first point told with it
        u32 slot;

        auto key() const { return std::tie(bodies, parts, slot); }
    };

    JPH::Vec3 m_fall{JPH::Vec3::sZero()};
    std::atomic<u32> m_unknown{}; // contacts of materials the library lacks

    std::atomic<u32> m_told{};
    xr_vector<Touch> m_slots; // as the jobs tell them
    xr_vector<Place> m_places; // of the slots, by the same number
    xr_vector<Touch> m_touches; // in order

    void meet(
        const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact, JPH::ContactSettings& settings);
    JPH::Vec3 fall_of(const JPH::Body& body) const;
    float closing_speed(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact) const;
    void tell(const Met& met1, const Met& met2, const JPH::ContactManifold& contact, bool held);
    Touch::Side side_of(const Met& met, JPH::Vec3Arg point, JPH::Vec3Arg normal) const;
};
} // namespace Solver
