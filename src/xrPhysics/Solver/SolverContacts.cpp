// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverContacts.h"

#include "SolverLevel.h"
#include "SolverShape.h"

#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/ph_ice.h"

#include <Jolt/Physics/Collision/TransformedShape.h>

#include <algorithm>

namespace Solver
{
namespace
{
// A body that lies on a surface is held within this of it, on either side; farther off it is still on its way.
constexpr float touch_gap = 0.005f;

const SGameMtl* known_material(u16 index) { return index < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(index) : nullptr; }

void slow_down(Record& record, const SGameMtl& ground, JPH::Vec3Arg normal)
{
    if (!ground.Flags.test(SGameMtl::flSlowDown) || (record.ray_motion && !ground.Flags.test(SGameMtl::flLiquid)))
        return;
    Record::Ground& found = record.ground;
    const float hold = 1.f - ground.fFlotationFactor;
    if (found.hold <= 0.f)
    {
        found.normal = to_engine(normal);
        found.passable = ground.Flags.test(SGameMtl::flPassable);
    }
    found.hold = std::max(found.hold, hold);
}

JPH::Vec3 middle_of(const JPH::Body& body, const JPH::SubShapeID& part)
{
    JPH::SubShapeID rest;
    return body.GetShape()
        ->GetSubShapeTransformedShape(
            part, body.GetCenterOfMassPosition(), body.GetRotation(), JPH::Vec3::sOne(), rest)
        .mShapePositionCOM;
}

// What stands is as heavy as the world.
float inverse_mass(const JPH::Body& body)
{
    return body.IsDynamic() ? body.GetMotionProperties()->GetInverseMass() : 0.f;
}

float half_square(float speed) { return 0.5f * speed * speed; }
} // namespace

bool PassedBy::CanCollide(const JPH::CollisionGroup& group1, const JPH::CollisionGroup& group2) const
{
    const auto index1 = group1.GetGroupID(), index2 = group2.GetGroupID();
    return index1 == JPH::CollisionGroup::cInvalidGroup || index2 == JPH::CollisionGroup::cInvalidGroup ||
        !pass_by(m_records[index1]->rules, m_records[index2]->rules);
}

Contacts::Contacts(u32 most) : m_slots(most), m_places(most) { m_touches.reserve(most); }

Contacts::Met::Met(const JPH::Body& of, const JPH::SubShapeID& at) : body(of), record(record_of(of)), part(at)
{
    const JPH::uint64 data = of.GetShape()->GetSubShapeUserData(at);
    material = part_material(data);
    bone = record ? part_bone(data) : u16(-1);
}

void Contacts::begin_step(const Fvector& fall)
{
    m_fall = to_jolt(fall);
    m_told = 0;
}

u32 Contacts::end_step()
{
    const u32 told = m_told, count = std::min(told, u32(m_slots.size()));
    const std::span<Place> places(m_places.data(), count);
    std::ranges::sort(places, {}, &Place::key);
    m_touches.clear();
    const Place* first = nullptr; // of the two shapes
    for (const Place& place : places)
    {
        if (!first || first->bodies != place.bodies || first->parts != place.parts)
            first = &place;
        // Two shapes a fast body has met twice in one step, near itself and on its way, are told of once.
        if (place.call == first->call)
            m_touches.push_back(m_slots[place.slot]);
    }
    return told - count;
}

// Gravity has moved every body by now but those that slept until this step.
JPH::Vec3 Contacts::fall_of(const JPH::Body& body) const
{
    return body.IsDynamic() && body.GetLinearVelocity() != JPH::Vec3::sZero() ?
        m_fall * body.GetMotionProperties()->GetGravityFactor() :
        JPH::Vec3::sZero();
}

float Contacts::closing_speed(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact) const
{
    const JPH::Vec3 fall = fall_of(body2) - fall_of(body1);
    float fastest = 0.f;
    for (JPH::uint point = 0; point < contact.mRelativeContactPointsOn1.size(); ++point)
    {
        const JPH::Vec3 apart = body2.GetPointVelocity(contact.GetWorldSpaceContactPointOn2(point)) -
            body1.GetPointVelocity(contact.GetWorldSpaceContactPointOn1(point)) - fall;
        fastest = std::max(fastest, -apart.Dot(contact.mWorldSpaceNormal));
    }
    return fastest;
}

Touch::Side Contacts::side_of(const Met& met, JPH::Vec3Arg point, JPH::Vec3Arg normal) const
{
    Touch::Side side;
    side.material = met.material;
    if (!met.record)
        return side;
    const JPH::Body& body = met.body;
    const JPH::Vec3 fall = fall_of(body);
    const float mass = body.IsStatic() ? 0.f : 1.f / body.GetMotionProperties()->GetInverseMassUnchecked();
    side.body = BodyId(body.GetID().GetIndexAndSequenceNumber());
    side.bone = met.bone;
    side.middle = to_engine(middle_of(body, met.part));
    side.energy = mass * half_square(std::max(0.f, -(body.GetLinearVelocity() - fall).Dot(normal)));
    side.impact = _abs((body.GetPointVelocity(point) - fall).Dot(normal)) * _sqrt(mass);
    return side;
}

void Contacts::tell(const Met& met1, const Met& met2, const JPH::ContactManifold& contact, bool held)
{
    const JPH::uint points = contact.mRelativeContactPointsOn1.size();
    const u32 call = m_told.fetch_add(points, std::memory_order_relaxed);
    if (call >= m_slots.size())
        return;

    const bool swapped = !met1.record;
    const Met& first = swapped ? met2 : met1;
    const Met& second = swapped ? met1 : met2;
    // The solver's normal goes from the first body to the second one.
    const JPH::Vec3 normal = swapped ? contact.mWorldSpaceNormal : -contact.mWorldSpaceNormal;
    const JPH::Vec3 apart = (first.body.GetLinearVelocity() - fall_of(first.body)) -
        (second.body.GetLinearVelocity() - fall_of(second.body));
    const float inverse_masses = inverse_mass(first.body) + inverse_mass(second.body);

    Touch touch;
    touch.normal = to_engine(normal);
    touch.depth = std::max(0.f, contact.mPenetrationDepth);
    touch.energy = inverse_masses > 0.f ? half_square(std::max(0.f, -apart.Dot(normal))) / inverse_masses : 0.f;
    touch.held = held;
    if (!second.record)
        touch.triangle = LevelShape::triangle_of(second.part);

    const auto pair = [](u32 one, u32 other) { return u64(one) << 32 | other; };
    const Place place{
        pair(met1.body.GetID().GetIndexAndSequenceNumber(), met2.body.GetID().GetIndexAndSequenceNumber()),
        pair(met1.part.GetValue(), met2.part.GetValue()), call, 0};
    const u32 end = std::min(call + points, u32(m_slots.size()));
    for (u32 slot = call; slot < end; ++slot)
    {
        const JPH::uint number = slot - call;
        const JPH::Vec3 point =
            swapped ? contact.GetWorldSpaceContactPointOn1(number) : contact.GetWorldSpaceContactPointOn2(number);
        touch.point = to_engine(point);
        touch.first = side_of(first, point, normal);
        touch.second = side_of(second, point, -normal);
        m_slots[slot] = touch;
        m_places[slot] = place;
        m_places[slot].slot = slot;
    }
}

void Contacts::meet(
    const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact, JPH::ContactSettings& settings)
{
    Met met1(body1, contact.mSubShapeID1), met2(body2, contact.mSubShapeID2);
    Met* const level = !met1.record ? &met1 : !met2.record ? &met2 : nullptr;
    if (level)
    {
        const Fvector at = to_engine(
            level == &met1 ? contact.GetWorldSpaceContactPointOn1(0) : contact.GetWorldSpaceContactPointOn2(0));
        level->material = ph_contact_material(level->material, &at.x, contact.mPenetrationDepth);
    }

    const SGameMtl* const material1 = known_material(met1.material);
    const SGameMtl* const material2 = known_material(met2.material);
    if (!material1 || !material2)
    {
        settings.mIsSensor = true;
        const u32 count = ++m_unknown;
        if (count <= 5 || count % 500 == 0)
            Msg("! Collision: material not found (%u / %u) - contact skipped (case %u)", met1.material, met2.material,
                count);
        return;
    }

    static constexpr SPHContactRules plain{};
    const SPHContactRules& rules1 = met1.record ? met1.record->rules : plain;
    const SPHContactRules& rules2 = met2.record ? met2.record->rules : plain;
    bool held = !rules1.ghost && !rules2.ghost;
    if (level)
    {
        Record& record = level == &met1 ? *met2.record : *met1.record;
        const SGameMtl& ground = level == &met1 ? *material1 : *material2;
        if (contact.mPenetrationDepth >= -touch_gap)
            slow_down(record, ground, contact.mWorldSpaceNormal);
        const auto stops_actor = [](const SGameMtl& material) { return material.Flags.test(SGameMtl::flActorObstacle); };
        if (ground.Flags.test(SGameMtl::flPassable) && !record.rules.all_obstacles &&
            !(record.rules.actor_obstacles && (stops_actor(*material1) || stops_actor(*material2))))
            held = false;
    }

    // Shapes near each other have met once they come together in this step.
    const float closing = closing_speed(body1, body2, contact);
    const float gap = -contact.mPenetrationDepth;
    const bool touch = gap <= touch_gap || gap <= closing * fixed_step;
    if (touch && (rules1.heard || rules2.heard))
        tell(met1, met2, contact, held);
    settings.mIsSensor = !held;
    if (!held)
        return;

    if (touch)
    {
        for (const Met* const met : {&met1, &met2})
            if (met->record)
                met->record->held_at.fetch_add(contact.mRelativeContactPointsOn1.size(), std::memory_order_relaxed);
    }
    settings.mCombinedFriction = material1->fPHFriction * material2->fPHFriction * rules1.grip * rules2.grip;
    settings.mCombinedRestitution = 0.f;
    if (material1->Flags.test(SGameMtl::flBounceable) && material2->Flags.test(SGameMtl::flBounceable) &&
        closing > std::max(material1->fPHBounceStartVelocity, material2->fPHBounceStartVelocity))
    {
        settings.mCombinedRestitution = std::min(material1->fPHBouncing, material2->fPHBouncing);
    }
    if (rules1.others_stand != rules2.others_stand)
    {
        float& weight = rules1.others_stand ? settings.mInvMassScale2 : settings.mInvMassScale1;
        float& inertia = rules1.others_stand ? settings.mInvInertiaScale2 : settings.mInvInertiaScale1;
        weight = inertia = 0.f;
    }
}
} // namespace Solver
