// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the world is made of, for the files of this folder that ask the library about bodies: the world itself, the
// questions about a place (SolverPlace.cpp), the walker and the vehicle.
#pragma once

#include "SolverWorld.h"

#include "SolverContacts.h"
#include "SolverJobs.h"
#include "SolverJoints.h"
#include "SolverLayers.h"
#include "SolverLevel.h"
#include "SolverMaterial.h"
#include "SolverRecord.h"
#include "xrPhysics/ph_ice.h"

#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <algorithm>

namespace Solver
{
class Vehicle;

// The library's own state, for as long as there is a world.
class Library
{
public:
    Library();
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

private:
    static inline u32 s_worlds = 0;
};

// Told by the jobs of a step too, one at a time: the library holds the lock of its active bodies meanwhile. A body
// another one woke begins to rest anew, and one that sleeps bears nothing.
class Waking final : public JPH::BodyActivationListener
{
public:
    void OnBodyActivated(const JPH::BodyID& id, JPH::uint64 record) override
    {
        reinterpret_cast<Record*>(record)->stirred = true;
        m_changed.push_back(id);
    }
    void OnBodyDeactivated(const JPH::BodyID& id, JPH::uint64 record) override
    {
        Record& asleep = *reinterpret_cast<Record*>(record);
        asleep.ground = {};
        asleep.load = {};
        asleep.before = {};
        asleep.held_at = 0;
        m_changed.push_back(id);
    }

    void end_step(const JPH::BodyLockInterface& bodies)
    {
        std::ranges::sort(m_changed, {}, &JPH::BodyID::GetIndexAndSequenceNumber);
        const auto same = std::ranges::unique(m_changed);
        m_changed.erase(same.begin(), same.end());
        m_told.clear();
        for (const JPH::BodyID& id : m_changed)
            if (bodies.TryGetBody(id))
                m_told.push_back(BodyId(id.GetIndexAndSequenceNumber()));
        m_changed.clear();
    }
    std::span<const BodyId> told() const { return m_told; }

private:
    xr_vector<JPH::BodyID> m_changed;
    xr_vector<BodyId> m_told;
};

inline JPH::BodyID body_id(BodyId id) { return JPH::BodyID(u32(id)); }
inline Fmatrix place_of(const JPH::Body& body) { return to_engine(body.GetPosition(), body.GetRotation()); }
// Of what is hung by its edge the origin stays where it is.
inline Fmatrix middle_place_of(const JPH::Body& body)
{
    return to_engine(body.GetCenterOfMassPosition(), body.GetRotation());
}
inline float mass_of(const JPH::Body& body)
{
    return body.IsStatic() ? 0.f : 1.f / body.GetMotionProperties()->GetInverseMassUnchecked();
}

// Those a body meets by its rules, for a question about it: `counts` has the last word about each but the level.
template <typename Counts>
class MeetsByRules final : public JPH::BodyFilter
{
public:
    MeetsByRules(const SPHContactRules& rules, const JPH::Body* self, Counts counts)
        : m_rules(rules), m_self(self), m_counts(counts)
    {
    }
    MeetsByRules(const JPH::Body& body, Counts counts) : MeetsByRules(record_of(body)->rules, &body, counts) {}

    bool ShouldCollideLocked(const JPH::Body& other) const override
    {
        const Record* const record = record_of(other);
        return !record || (&other != m_self && !pass_by(m_rules, record->rules) && m_counts(other, record->rules));
    }

private:
    const SPHContactRules& m_rules;
    const JPH::Body* m_self;
    Counts m_counts;
};

// The triangles of the level that hold a body by its rules, or the others alone. Water that is frozen over holds what
// has its feet on it.
class GroundFilter final : public JPH::ShapeFilter
{
public:
    GroundFilter(const SPHContactRules& rules, JPH::Vec3Arg feet, bool holding)
        : m_rules(rules), m_feet(feet), m_holding(holding)
    {
    }

    using JPH::ShapeFilter::ShouldCollide;
    bool ShouldCollide(
        const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* other, const JPH::SubShapeID& part) const override
    {
        if (other->GetSubType() != LevelShape::sub_type || part.IsEmpty())
            return true;
        const u16 material = u16(other->GetSubShapeUserData(part));
        const SGameMtl* ground = known_material(material);
        if (!ground)
            return false;
        if (ground->Flags.test(SGameMtl::flLiquid))
        {
            const float under = -static_cast<const LevelShape*>(other)->over(part, m_feet);
            const Fvector at = to_engine(m_feet);
            ground = known_material(ph_contact_material(material, &at.x, std::max(0.f, under)));
        }
        return ground_holds(*ground, nullptr, m_rules) == m_holding;
    }

private:
    const SPHContactRules& m_rules;
    JPH::Vec3 m_feet;
    bool m_holding;
};

struct World::Inside
{
    Library library;
    Jobs jobs;
    JPH::TempAllocatorImplWithMallocFallback scratch{16 * 1024 * 1024}; // of a step; more is taken from the heap
    Trees trees;
    LayerMeetsTree layer_meets_tree;
    LayersMeet layers_meet;
    Contacts contacts{8192};
    Waking waking;
    Records records;
    PassedBy passed_by{records};
    JPH::PhysicsSystem system;
    Joints joints{system};
    xr_vector<Vehicle*> vehicles;

    const CDB::MODEL& level;
    JPH::BodyID level_body;
    u32 terrain;
    float gravity{};
    u32 failed_steps{}, crowded_steps{};

    explicit Inside(const CDB::MODEL& level_model);

    JPH::BodyInterface& bodies() { return system.GetBodyInterfaceNoLock(); }
    JPH::Body& body(BodyId id) const
    {
        JPH::Body* const found = system.GetBodyLockInterfaceNoLock().TryGetBody(body_id(id));
        R_ASSERT2(found, "a body the solver does not know");
        return *found;
    }

    template <typename Visit>
    void each_awake(Visit&& visit)
    {
        const u32 count = system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
        const JPH::BodyID* const awake = system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
        for (u32 i = 0; i < count; ++i)
        {
            JPH::Body& body = *system.GetBodyLockInterfaceNoLock().TryGetBody(awake[i]);
            visit(body, *record_of(body));
        }
    }

    void stir(JPH::Body& body);
    void stir(JointId id);
    void stir_in(JPH::AABox box);
    void stir_beside(const JPH::Body& body);
    void follow_terrain();
    void begin_step();
    void report(JPH::EPhysicsUpdateError error, u32 untold);
};
} // namespace Solver
