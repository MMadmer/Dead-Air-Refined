// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverContacts.h"

#include "SolverRecord.h"

#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/ph_ice.h"

#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace Solver
{
namespace
{
// A body that lies on a surface is held within this of it, on either side; farther off it is still on its way.
constexpr float touch_gap = 0.005f;

const SGameMtl* known_material(u16 index) { return index < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(index) : nullptr; }

u16 material_at(const JPH::Body& body, const JPH::SubShapeID& part) { return u16(body.GetShape()->GetSubShapeUserData(part)); }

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
} // namespace

void Contacts::begin_step(const Fvector& fall) { m_fall = to_jolt(fall); }

float Contacts::closing_speed(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact) const
{
    const auto fall_of = [this](const JPH::Body& body) {
        return body.IsDynamic() ? m_fall * body.GetMotionProperties()->GetGravityFactor() : JPH::Vec3::sZero();
    };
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

void Contacts::meet(
    const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& contact, JPH::ContactSettings& settings)
{
    Record* const record1 = record_of(body1);
    Record* const record2 = record_of(body2);
    u16 index1 = material_at(body1, contact.mSubShapeID1);
    u16 index2 = material_at(body2, contact.mSubShapeID2);
    if (!record1 || !record2)
    {
        const Fvector at = to_engine(record1 ? contact.GetWorldSpaceContactPointOn2(0) : contact.GetWorldSpaceContactPointOn1(0));
        u16& ground = record1 ? index2 : index1;
        ground = ph_contact_material(ground, &at.x, contact.mPenetrationDepth);
    }

    const SGameMtl* const material1 = known_material(index1);
    const SGameMtl* const material2 = known_material(index2);
    if (!material1 || !material2)
    {
        settings.mIsSensor = true;
        const u32 count = ++m_unknown;
        if (count <= 5 || count % 500 == 0)
            Msg("! Collision: material not found (%u / %u) - contact skipped (case %u)", index1, index2, count);
        return;
    }

    if (!record1 || !record2)
    {
        const SGameMtl& ground = record1 ? *material2 : *material1;
        if (contact.mPenetrationDepth >= -touch_gap)
            slow_down(record1 ? *record1 : *record2, ground, contact.mWorldSpaceNormal);
        if (ground.Flags.test(SGameMtl::flPassable))
        {
            settings.mIsSensor = true;
            return;
        }
    }

    settings.mCombinedFriction = material1->fPHFriction * material2->fPHFriction;
    settings.mCombinedRestitution = 0.f;
    if (material1->Flags.test(SGameMtl::flBounceable) && material2->Flags.test(SGameMtl::flBounceable) &&
        closing_speed(body1, body2, contact) > std::max(material1->fPHBounceStartVelocity, material2->fPHBounceStartVelocity))
    {
        settings.mCombinedRestitution = std::min(material1->fPHBouncing, material2->fPHBouncing);
    }
}
} // namespace Solver
