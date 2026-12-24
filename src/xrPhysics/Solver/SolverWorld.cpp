// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverWorld.h"

#include "SolverContacts.h"
#include "SolverJobs.h"
#include "SolverJoints.h"
#include "SolverLayers.h"
#include "SolverLevel.h"
#include "SolverRecord.h"
#include "SolverShape.h"

#include "xrCDB/xrCDB.h"
#include "xrCommon/xr_smart_pointers.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace Solver
{
namespace
{
constexpr JPH::uint most_bodies = 16384;
constexpr JPH::uint most_pairs = 16384;
constexpr JPH::uint most_contacts = 10240;
constexpr u32 most_touches = 8192;
constexpr JPH::uint scratch_size = 16 * 1024 * 1024; // of a step; more is taken from the heap
// How far round a body that went away others are taken to have lain on it.
constexpr float neighbour_gap = 0.05f;

void trace_solver(const char* format, ...)
{
    string1024 line;
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    Msg("* [physics] %s", line);
}

#ifdef JPH_ENABLE_ASSERTS
bool solver_assert(const char* expression, const char* message, const char* file, JPH::uint line)
{
    Msg("! [physics] %s:%u: %s %s", file, line, expression, message ? message : "");
    return true;
}
#endif

// The library's own state, for as long as there is a world.
class Library
{
public:
    Library()
    {
        if (s_worlds++)
            return;
        JPH::Allocate = [](size_t size) { return Memory.mem_alloc(size); };
        JPH::Reallocate = [](void* block, size_t, size_t size) { return Memory.mem_realloc(block, size); };
        JPH::Free = [](void* block) { Memory.mem_free(block); };
        JPH::AlignedAllocate = [](size_t size, size_t alignment) { return Memory.mem_alloc(size, alignment); };
        JPH::AlignedFree = [](void* block) { Memory.mem_free(block); };
        JPH::Trace = trace_solver;
        JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = solver_assert;)
        JPH::Factory::sInstance = new JPH::Factory;
        JPH::RegisterTypes();
        LevelShape::register_type();
    }
    ~Library()
    {
        if (--s_worlds)
            return;
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }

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

JPH::PhysicsSettings solver_settings()
{
    JPH::PhysicsSettings settings;
    settings.mPenetrationSlop = 0.005f;
    // The contacts decide what bounces (SolverContacts.h) and the world what may rest: a body allowed to sleep has
    // rested already, so it sleeps in the next step with whatever it touches.
    settings.mMinVelocityForRestitution = 0.f;
    settings.mTimeBeforeSleep = 1.0e-6f;
    settings.mPointVelocitySleepThreshold = 1.0e12f;
    return settings;
}

JPH::EMotionType motion_type(Motion motion)
{
    switch (motion)
    {
    case Motion::still: return JPH::EMotionType::Static;
    case Motion::led: return JPH::EMotionType::Kinematic;
    default: return JPH::EMotionType::Dynamic;
    }
}

JPH::MassProperties mass_properties(const Mass& mass)
{
    JPH::MassProperties properties;
    // What stands or is led may have none, and the library wants one of every body.
    if (mass.amount <= 0.f)
    {
        properties.mMass = 1.f;
        properties.mInertia = JPH::Mat44::sIdentity();
        return properties;
    }
    const Fmatrix33& inertia = mass.inertia;
    properties.mMass = mass.amount;
    properties.mInertia = JPH::Mat44(JPH::Vec4(to_jolt(inertia.i), 0.f), JPH::Vec4(to_jolt(inertia.j), 0.f),
        JPH::Vec4(to_jolt(inertia.k), 0.f), JPH::Vec4(0.f, 0.f, 0.f, 1.f));
    return properties;
}

// The contacts of such parts may be told as those of one.
bool all_alike(std::span<const Part> parts)
{
    return std::ranges::all_of(parts, [&parts](const Part& part) { return part_data(part) == part_data(parts.front()); });
}

JPH::BodyID body_id(BodyId id) { return JPH::BodyID(u32(id)); }
Fmatrix place_of(const JPH::Body& body) { return to_engine(body.GetPosition(), body.GetRotation()); }

void begin_load(const JPH::Body& body, Record& record)
{
    record.before = {body.GetLinearVelocity(), body.GetAngularVelocity(), body.GetAccumulatedForce(),
        body.GetAccumulatedTorque(), body.GetMotionProperties()->GetGravityFactor()};
}

// What nothing else can have done to the motion was done by the contacts and the joints.
void end_load(const JPH::Body& body, Record& record, JPH::Vec3Arg gravity)
{
    const Record::Before& before = record.before;
    const JPH::MotionProperties& motion = *body.GetMotionProperties();
    const float mass = 1.f / motion.GetInverseMass();
    const auto inertia_by = [&](JPH::Vec3Arg v) {
        const JPH::Quat axes = body.GetRotation() * motion.GetInertiaRotation();
        return axes * (motion.GetInverseInertiaDiagonal().Reciprocal() * axes.InverseRotate(v));
    };
    const JPH::Vec3 pushed = mass / fixed_step * (body.GetLinearVelocity() - before.velocity);
    const JPH::Vec3 turned = inertia_by((body.GetAngularVelocity() - before.turning) / fixed_step);
    record.load.force = to_engine(pushed - before.force - mass * before.weight * gravity);
    record.load.torque = to_engine(turned - before.torque + before.turning.Cross(inertia_by(before.turning)));
    record.load.holds = record.held_at + record.joints;
}

// What the air and the ground hold back of a body's motion, and its rest. The forces act in the next step.
void slow_and_rest(JPH::Body& body, Record& record)
{
    const Air& air = record.air;
    const JPH::Vec3 velocity = body.GetLinearVelocity() / air.linear_scale;
    const JPH::Vec3 turning = body.GetAngularVelocity() / air.angular_scale;
    body.SetLinearVelocity(velocity);
    body.SetAngularVelocity(turning);

    if (!record.stirred)
    {
        const bool rests = record.rest.update(place_of(body), to_engine(velocity), to_engine(turning));
        if (rests != body.GetAllowSleeping())
            body.SetAllowSleeping(rests);
    }

    // No force takes more than the whole velocity.
    const float speed = velocity.Length();
    const float most = 1.f / (body.GetMotionProperties()->GetInverseMass() * fixed_step);
    body.AddTorque(-air.angular * turning);
    body.AddForce(-std::min(air.linear * speed, most) * velocity);

    Record::Ground& ground = record.ground;
    if (ground.hold > 0.f)
    {
        const float hold = 10000.f * ground.hold * ground.hold;
        JPH::Vec3 force = -std::min(hold * speed, most) * velocity;
        if (!ground.passable)
        {
            const JPH::Vec3 normal = to_jolt(ground.normal);
            force -= force.Dot(normal) * normal;
        }
        body.AddForce(force);
        ground = {};
    }
}

// Those a body meets by its rules, for a question about it.
template <typename Counts>
class Met final : public JPH::BodyFilter
{
public:
    Met(const JPH::Body& body, Counts counts) : m_body(body), m_counts(counts) {}

    bool ShouldCollideLocked(const JPH::Body& other) const override
    {
        if (&other == &m_body || !m_body.GetCollisionGroup().CanCollide(other.GetCollisionGroup()))
            return false;
        const Record* const record = record_of(other);
        return !record || m_counts(record->rules);
    }

private:
    const JPH::Body& m_body;
    Counts m_counts;
};

// The nearest thing that stands against a way: what a body already touches lets it go along and away.
class InTheWay final : public JPH::CastShapeCollector
{
public:
    InTheWay(JPH::Vec3Arg way, const JPH::Body& level) : m_way(way.Normalized()), m_level(level) {}

    void AddHit(const JPH::ShapeCastResult& hit) override
    {
        const JPH::Vec3 out = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
        if (hit.mFraction >= m_share || out.Dot(m_way) > -least_against)
            return;
        // A body slides over the edge of a triangle that lies along the way.
        if (hit.mBodyID2 == m_level.GetID() &&
            m_level.GetShape()->GetSurfaceNormal(hit.mSubShapeID2, JPH::Vec3::sZero()).Dot(m_way) > -least_against)
            return;
        m_share = hit.mFraction;
        m_normal = out;
        UpdateEarlyOutFraction(hit.GetEarlyOutFraction());
    }

    float share() const { return m_share; } // of the way that is free
    JPH::Vec3 normal() const { return m_normal; }

private:
    static constexpr float least_against = 0.01f;

    JPH::Vec3 m_way;
    const JPH::Body& m_level;
    JPH::Vec3 m_normal{JPH::Vec3::sZero()};
    float m_share{1.f};
};
} // namespace

struct World::Inside
{
    Library library;
    Jobs jobs;
    JPH::TempAllocatorImplWithMallocFallback scratch{scratch_size};
    Trees trees;
    LayerMeetsTree layer_meets_tree;
    LayersMeet layers_meet;
    Contacts contacts{most_touches};
    Waking waking;
    Records records;
    PassedBy passed_by{records};
    JPH::PhysicsSystem system;
    Joints joints{system};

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

World::Inside::Inside(const CDB::MODEL& level_model) : level(level_model), terrain(level_model.terrain_serial())
{
    records.resize(most_bodies);
    system.Init(most_bodies, 0, most_pairs, most_contacts, trees, layer_meets_tree, layers_meet);
    system.SetPhysicsSettings(solver_settings());
    system.SetContactListener(&contacts);
    system.SetBodyActivationListener(&waking);

    JPH::BodyCreationSettings settings(
        new LevelShape(level), JPH::RVec3::sZero(), JPH::Quat::sIdentity(), JPH::EMotionType::Static, level_layer);
    // Every triangle has a material of its own, and a body slides over the edges between them.
    settings.mUseManifoldReduction = false;
    settings.mEnhancedInternalEdgeRemoval = true;
    level_body = bodies().CreateAndAddBody(settings, JPH::EActivation::DontActivate);
}

// Whatever happens to a body from outside lets it move at least until it has rested anew.
void World::Inside::stir(JPH::Body& body)
{
    if (body.IsStatic())
        return;
    record_of(body)->stirred = true;
    bodies().ActivateBody(body.GetID());
}

void World::Inside::stir(JointId id)
{
    for (JPH::Body* const body : {joints[id].GetBody1(), joints[id].GetBody2()})
        stir(*body);
}

void World::Inside::stir_in(JPH::AABox box)
{
    box.ExpandBy(JPH::Vec3::sReplicate(neighbour_gap));
    JPH::AllHitCollisionCollector<JPH::CollideShapeBodyCollector> found;
    system.GetBroadPhaseQuery().CollideAABox(box, found);
    // The level is always among them, and is passed over like all that stands still.
    for (const JPH::BodyID& id : found.mHits)
        stir(*system.GetBodyLockInterfaceNoLock().TryGetBody(id));
}

// Those the body may hold up or keep from moving; one that is alone passes them all.
void World::Inside::stir_beside(const JPH::Body& body)
{
    if (!record_of(body)->rules.alone)
        stir_in(body.GetWorldSpaceBounds());
}

// The contacts of a step are kept for bodies that hardly moved; over another ground they are asked for again.
void World::Inside::follow_terrain()
{
    const u32 serial = level.terrain_serial();
    if (serial == terrain)
        return;
    terrain = serial;
    bodies().InvalidateContactCache(level_body);
}

void World::Inside::begin_step()
{
    each_awake([](JPH::Body& body, Record& record) {
        if (body.IsKinematic())
        {
            if (!record.told)
            {
                body.SetLinearVelocity(JPH::Vec3::sZero());
                body.SetAngularVelocity(JPH::Vec3::sZero());
            }
            body.SetAllowSleeping(!record.told);
            record.told = false;
        }
        else if (record.stirred.exchange(false))
        {
            body.SetAllowSleeping(false);
            record.rest.restart(
                place_of(body), to_engine(body.GetLinearVelocity()), to_engine(body.GetAngularVelocity()));
        }
        record.held_at = 0;
        if (body.IsDynamic())
            begin_load(body, record);
    });
    contacts.begin_step(Fvector().set(0.f, -gravity * fixed_step, 0.f));
}

void World::Inside::report(JPH::EPhysicsUpdateError error, u32 untold)
{
    const auto counted = [](u32& cases) { return ++cases <= 5 || cases % 500 == 0; };
    if (error != JPH::EPhysicsUpdateError::None && counted(failed_steps))
        Msg("! [physics] more contacts than a step can hold (%u): some were left out (case %u)", u32(error),
            failed_steps);
    if (untold && counted(crowded_steps))
        Msg("! [physics] more contacts than the game can be told of: %u were left out (case %u)", untold, crowded_steps);
}

World::World(const CDB::MODEL& level) : m_inside(std::make_unique<Inside>(level))
{
    set_gravity(default_world_gravity);
}
World::~World() = default;

BodyId World::add(const BodyDesc& desc)
{
    Inside& in = *m_inside;
    auto record = xr_make_unique<Record>(desc);
    const Fmatrix& place = desc.place;
    JPH::BodyCreationSettings settings(shape_of(desc.parts, desc.mass.center), to_jolt(place.c),
        turn_of(place.i, place.j, place.k), motion_type(desc.motion), layer_of(desc.classes, desc.group));
    settings.mUserData = reinterpret_cast<JPH::uint64>(record.get());
    settings.mAllowDynamicOrKinematic = true;
    settings.mUseManifoldReduction = all_alike(desc.parts);
    settings.mApplyGyroscopicForce = true;
    settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
    settings.mAllowSleeping = false;
    settings.mLinearDamping = settings.mAngularDamping = 0.f;
    settings.mMaxLinearVelocity = desc.air.linear_limit;
    settings.mMaxAngularVelocity = desc.air.angular_limit;
    settings.mGravityFactor = desc.falls ? 1.f : 0.f;
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
    settings.mMassPropertiesOverride = mass_properties(desc.mass);

    JPH::Body* const body = in.bodies().CreateBody(settings);
    if (!body)
    {
        Msg("! [physics] no room for another body: %u is the most", most_bodies);
        return BodyId::none;
    }
    const JPH::BodyID id = body->GetID();
    body->SetCollisionGroup(JPH::CollisionGroup(&in.passed_by, id.GetIndex(), 0));
    in.records[id.GetIndex()] = std::move(record);
    in.bodies().AddBody(id, desc.motion == Motion::still ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    return BodyId(id.GetIndexAndSequenceNumber());
}

void World::remove(BodyId id)
{
    Inside& in = *m_inside;
    const JPH::BodyID gone = body_id(id);
    R_ASSERT2(!record_of(in.body(id))->joints, "a body leaves the solver before its joints");
    in.stir_beside(in.body(id));
    in.bodies().RemoveBody(gone);
    in.bodies().DestroyBody(gone);
    in.records[gone.GetIndex()].reset();
}

void World::step()
{
    Inside& in = *m_inside;
    in.follow_terrain();
    in.begin_step();
    JPH::EPhysicsUpdateError error{};
    in.jobs.run([&] { error = in.system.Update(fixed_step, 1, &in.scratch, &in.jobs); });
    in.report(error, in.contacts.end_step());
    in.each_awake([gravity = in.system.GetGravity()](JPH::Body& body, Record& record) {
        if (!body.IsDynamic())
            return;
        end_load(body, record, gravity);
        slow_and_rest(body, record);
    });
    in.waking.end_step(in.system.GetBodyLockInterfaceNoLock());
}

std::span<const Touch> World::touches() const { return m_inside->contacts.touches(); }
std::span<const BodyId> World::changed_rest() const { return m_inside->waking.told(); }

void World::set_gravity(float gravity)
{
    m_inside->gravity = gravity;
    m_inside->system.SetGravity(JPH::Vec3(0.f, -gravity, 0.f));
}

void World::level_changed(const Fbox& where)
{
    m_inside->bodies().InvalidateContactCache(m_inside->level_body);
    m_inside->stir_in(JPH::AABox(to_jolt(where.vMin), to_jolt(where.vMax)));
}

Fmatrix World::place(BodyId id) const { return place_of(m_inside->body(id)); }

void World::set_place(BodyId id, const Fmatrix& place)
{
    Inside& in = *m_inside;
    JPH::Body& body = in.body(id);
    in.stir_beside(body);
    in.bodies().SetPositionAndRotation(
        body.GetID(), to_jolt(place.c), turn_of(place.i, place.j, place.k), JPH::EActivation::Activate);
    in.stir(body);
}

void World::lead(BodyId id, const Fmatrix& place)
{
    JPH::Body& body = m_inside->body(id);
    VERIFY(body.IsKinematic());
    record_of(body)->told = true;
    m_inside->bodies().MoveKinematic(body.GetID(), to_jolt(place.c), turn_of(place.i, place.j, place.k), fixed_step);
}

Fvector World::middle(BodyId id) const { return to_engine(m_inside->body(id).GetCenterOfMassPosition()); }
Fvector World::velocity(BodyId id) const { return to_engine(m_inside->body(id).GetLinearVelocity()); }
Fvector World::turning(BodyId id) const { return to_engine(m_inside->body(id).GetAngularVelocity()); }
Fvector World::velocity_at(BodyId id, const Fvector& point) const
{
    return to_engine(m_inside->body(id).GetPointVelocity(to_jolt(point)));
}

void World::set_velocity(BodyId id, const Fvector& velocity, const Fvector& turning)
{
    JPH::Body& body = m_inside->body(id);
    if (body.IsStatic())
        return;
    body.SetLinearVelocityClamped(to_jolt(velocity));
    body.SetAngularVelocityClamped(to_jolt(turning));
    m_inside->stir(body);
}

void World::push(BodyId id, const Fvector& impulse, const Fvector& at)
{
    JPH::Body& body = m_inside->body(id);
    if (!body.IsDynamic())
        return;
    body.AddImpulse(to_jolt(impulse), to_jolt(at));
    m_inside->stir(body);
}

Fvector World::force(BodyId id) const
{
    const JPH::Body& body = m_inside->body(id);
    return body.IsDynamic() ? to_engine(body.GetAccumulatedForce()) : Fvector{};
}

Fvector World::torque(BodyId id) const
{
    const JPH::Body& body = m_inside->body(id);
    return body.IsDynamic() ? to_engine(body.GetAccumulatedTorque()) : Fvector{};
}

void World::set_force(BodyId id, const Fvector& force, const Fvector& torque)
{
    JPH::Body& body = m_inside->body(id);
    if (!body.IsDynamic())
        return;
    body.ResetForce();
    body.ResetTorque();
    add_force(id, force, torque);
}

void World::add_force(BodyId id, const Fvector& force, const Fvector& torque)
{
    JPH::Body& body = m_inside->body(id);
    if (!body.IsDynamic())
        return;
    body.AddForce(to_jolt(force));
    body.AddTorque(to_jolt(torque));
    m_inside->stir(body);
}

float World::sunk(BodyId id) const
{
    const Inside& in = *m_inside;
    const JPH::Body& body = in.body(id);
    const Met others(body, [owner = record_of(body)->rules.owner](const SPHContactRules& rules) {
        return !rules.alone && (!owner || rules.owner != owner);
    });
    JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> deepest;
    in.system.GetNarrowPhaseQueryNoLock().CollideShape(body.GetShape(), JPH::Vec3::sOne(),
        body.GetCenterOfMassTransform(), {}, body.GetCenterOfMassPosition(), deepest,
        in.system.GetDefaultBroadPhaseLayerFilter(body.GetObjectLayer()),
        in.system.GetDefaultLayerFilter(body.GetObjectLayer()), others);
    return deepest.HadHit() ? deepest.mHit.mPenetrationDepth : 0.f;
}

Fvector World::free_way(std::span<const BodyId> ids, const Fvector& way) const
{
    // A corner takes two turns.
    constexpr u32 most_turns = 4;
    constexpr float least_way = 0.001f;

    const Inside& in = *m_inside;
    JPH::ShapeCastSettings settings;
    settings.mReturnDeepestPoint = true;
    const JPH::Body& level = *in.system.GetBodyLockInterfaceNoLock().TryGetBody(in.level_body);
    const JPH::Vec3 whole = to_jolt(way);
    JPH::Vec3 gone = JPH::Vec3::sZero(), left = whole;
    for (u32 turn = 0; turn < most_turns && left.Length() > least_way; ++turn)
    {
        InTheWay nearest(left, level);
        for (const BodyId id : ids)
        {
            const JPH::Body& body = in.body(id);
            const Met holding(body, [](const SPHContactRules& rules) { return !rules.ghost; });
            const JPH::RShapeCast cast(
                body.GetShape(), JPH::Vec3::sOne(), body.GetCenterOfMassTransform().PostTranslated(gone), left);
            in.system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, body.GetCenterOfMassPosition(), nearest,
                in.system.GetDefaultBroadPhaseLayerFilter(body.GetObjectLayer()),
                in.system.GetDefaultLayerFilter(body.GetObjectLayer()), holding);
        }
        gone += nearest.share() * left;
        left *= 1.f - nearest.share();
        left -= left.Dot(nearest.normal()) * nearest.normal();
        if (left.Dot(whole) <= 0.f)
            break;
    }
    return to_engine(gone);
}

void World::reshape(BodyId id, std::span<const Part> parts, const Mass& mass)
{
    Inside& in = *m_inside;
    JPH::Body& body = in.body(id);
    in.stir_beside(body);
    const JPH::Vec3 moved = to_jolt(mass.center) - body.GetShape()->GetCenterOfMass();
    if (!body.IsStatic())
        body.SetLinearVelocityClamped(body.GetPointVelocityCOM(body.GetRotation() * moved));
    in.bodies().SetShape(body.GetID(), shape_of(parts, mass.center), false, JPH::EActivation::DontActivate);
    body.GetMotionPropertiesUnchecked()->SetMassProperties(JPH::EAllowedDOFs::All, mass_properties(mass));
    body.SetUseManifoldReduction(all_alike(parts));
    in.joints.center_moved(body.GetID(), moved);
    in.stir(body);
}

void* World::owner(BodyId id) const { return record_of(m_inside->body(id))->owner; }

void World::set_falls(BodyId id, bool falls)
{
    JPH::Body& body = m_inside->body(id);
    body.GetMotionPropertiesUnchecked()->SetGravityFactor(falls ? 1.f : 0.f);
    m_inside->stir(body);
}

void World::set_rest(BodyId id, const SAllDDOParams& limits)
{
    JPH::Body& body = m_inside->body(id);
    record_of(body)->rest = RestTest(limits);
    m_inside->stir(body);
}

void World::set_motion(BodyId id, Motion motion)
{
    Inside& in = *m_inside;
    JPH::Body& body = in.body(id);
    in.bodies().SetMotionType(body.GetID(), motion_type(motion), JPH::EActivation::Activate);
    record_of(body)->load = {};
    in.stir(body);
}

void World::set_classes(BodyId id, CLClassBits classes, CGID group)
{
    Inside& in = *m_inside;
    JPH::Body& body = in.body(id);
    in.stir_beside(body);
    in.bodies().SetObjectLayer(body.GetID(), layer_of(classes, group));
    in.stir(body);
}

const SPHContactRules& World::rules(BodyId id) const { return record_of(m_inside->body(id))->rules; }

void World::set_rules(BodyId id, const SPHContactRules& rules)
{
    Inside& in = *m_inside;
    JPH::Body& body = in.body(id);
    in.stir_beside(body);
    record_of(body)->rules = rules;
    in.stir(body);
}

void World::set_air(BodyId id, const Air& air)
{
    JPH::Body& body = m_inside->body(id);
    record_of(body)->air = air;
    JPH::MotionProperties& motion = *body.GetMotionPropertiesUnchecked();
    motion.SetMaxLinearVelocity(air.linear_limit);
    motion.SetMaxAngularVelocity(air.angular_limit);
}

JointId World::join(const JointDesc& desc)
{
    Inside& in = *m_inside;
    JPH::Body& first = desc.first == BodyId::none ? JPH::Body::sFixedToWorld : in.body(desc.first);
    JPH::Body& second = in.body(desc.second);
    const JointId id = in.joints.add(desc, first, second);
    for (const JPH::Body* const body : {&first, &second})
        if (Record* const record = record_of(*body))
            ++record->joints;
    in.stir(id);
    return id;
}

void World::unjoin(JointId id)
{
    Inside& in = *m_inside;
    in.stir(id);
    for (const JPH::Body* const body : {in.joints[id].GetBody1(), in.joints[id].GetBody2()})
        if (Record* const record = record_of(*body))
            --record->joints;
    in.joints.remove(id);
}

void World::rejoin(JointId id, BodyId first)
{
    Inside& in = *m_inside;
    if (Record* const record = record_of(*in.joints[id].GetBody1()))
        --record->joints;
    ++record_of(in.body(first))->joints;
    in.stir(id);
    in.joints.move(id, in.body(first));
    in.stir(id);
}

void World::set_limits(JointId id, u32 axis, const JointLimits& limits)
{
    m_inside->joints.set_limits(id, axis, limits);
    m_inside->stir(id);
}

void World::set_drive(JointId id, u32 axis, const JointDrive& drive)
{
    m_inside->joints.set_drive(id, axis, drive);
    m_inside->stir(id);
}

void World::set_spring(JointId id, const JointSpring& spring)
{
    m_inside->joints.set_spring(id, spring);
    m_inside->stir(id);
}

float World::position(JointId id, u32 axis) const { return m_inside->joints.position(id, axis); }
float World::speed(JointId id, u32 axis) const { return m_inside->joints.speed(id, axis); }
Fvector World::point(JointId id) const { return m_inside->joints.point(id); }
Fvector World::direction(JointId id, u32 axis) const { return m_inside->joints.direction(id, axis); }
Fvector World::hold(JointId id) const { return m_inside->joints.hold(id); }

const Load& World::load(BodyId id) const { return record_of(m_inside->body(id))->load; }

bool World::awake(BodyId id) const { return m_inside->body(id).IsActive(); }
u32 World::awake_count() const { return m_inside->system.GetNumActiveBodies(JPH::EBodyType::RigidBody); }
void World::wake(BodyId id) { m_inside->stir(m_inside->body(id)); }
void World::put_to_rest(BodyId id) { m_inside->bodies().DeactivateBody(body_id(id)); }
} // namespace Solver
