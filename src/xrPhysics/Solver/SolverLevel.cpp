// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverLevel.h"

#include "SolverInside.h"

#include "xrCDB/xrCDB.h"

#include <Jolt/Geometry/Plane.h>
#include <Jolt/Geometry/RayTriangle.h>
#include <Jolt/Physics/Body/MassProperties.h>
#include <Jolt/Physics/Collision/CastConvexVsTriangles.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CastSphereVsTriangles.h>
#include <Jolt/Physics/Collision/CollideConvexVsTriangles.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollideSphereVsTriangles.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/PhysicsMaterial.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/ConvexShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/SubShapeID.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/TransformedShape.h>

namespace Solver
{
namespace
{
// A level with a voxel terrain numbers its triangles over all of 32 bits.
constexpr JPH::uint triangle_id_bits = 32;
// The level is wherever a body is: what lies in a place is asked of the static collision, which grows with a terrain.
constexpr float level_reach = 100000.f;
// The static collision knows no neighbours of a triangle; the inner edges are told by the contacts themselves.
constexpr JPH::uint8 every_edge = 0b111;

JPH::Vec3 corner_of(const CDB::MODEL& level, const JPH::SubShapeID& id, u32 corner)
{
    return to_jolt(level.get_verts()[level.get_tris()[LevelShape::triangle_of(id)].verts[corner]]);
}

bool passed_through(u32 material)
{
    const SGameMtl* const known = known_material(material);
    return known && known->Flags.test(SGameMtl::flPassable);
}

template <typename Against>
void meet_triangles(
    const CDB::MODEL& level, const JPH::AABox& box, const JPH::SubShapeIDCreator& id, bool passable, Against&& against)
{
    static thread_local CDB::COLLIDER collider;
    collider.box_query(0, &level, to_engine(box.GetCenter()), to_engine(box.GetExtent()));
    for (const CDB::RESULT& triangle : *collider.r_get())
    {
        if (!passable && passed_through(triangle.face.material))
            continue;
        if (!against(to_jolt(triangle.verts[0]), to_jolt(triangle.verts[1]), to_jolt(triangle.verts[2]),
                id.PushID(u32(triangle.id), triangle_id_bits).GetID()))
            return;
    }
}

// Every solid triangle a ray meets, until `visit(fraction, id)` answers false.
template <typename Visit>
void meet_ray(const CDB::MODEL& level, const JPH::RayCast& ray, bool both_sides, const JPH::SubShapeIDCreator& id, Visit&& visit)
{
    const float length = ray.mDirection.Length();
    if (length <= 0.f)
        return;
    struct Asked
    {
        const JPH::RayCast& ray;
        bool both_sides;
        const JPH::SubShapeIDCreator& id;
        Visit& visit;
    } asked{ray, both_sides, id, visit};
    CDB::ray_visit(0, level, to_engine(ray.mOrigin), to_engine(ray.mDirection / length), length,
        [](void* context, const CDB::RAY_HIT& hit) {
            const Asked& ask = *static_cast<const Asked*>(context);
            if (passed_through(hit.material))
                return true;
            const JPH::Vec3 a = to_jolt(hit.verts[0]), b = to_jolt(hit.verts[1]), c = to_jolt(hit.verts[2]);
            if (!ask.both_sides && (c - a).Cross(b - a).Dot(ask.ray.mDirection) < 0.f)
                return true;
            const float fraction = JPH::RayTriangle(ask.ray.mOrigin, ask.ray.mDirection, a, b, c);
            return ask.visit(fraction, ask.id.PushID(hit.id, triangle_id_bits).GetID());
        },
        &asked);
}

struct ConvexTouch : JPH::CollideConvexVsTriangles
{
    using CollideConvexVsTriangles::CollideConvexVsTriangles;
    using Body = JPH::ConvexShape;
    JPH::AABox reach() const { return mBoundsOf1InSpaceOf2; }
    bool over() const { return mCollector.ShouldEarlyOut(); }
};

struct BallTouch : JPH::CollideSphereVsTriangles
{
    using CollideSphereVsTriangles::CollideSphereVsTriangles;
    using Body = JPH::SphereShape;
    JPH::AABox reach() const { return JPH::AABox(mSphereCenterIn2, _sqrt(mRadiusPlusMaxSeparationSq)); }
    bool over() const { return mCollector.ShouldEarlyOut(); }
};

struct ConvexWay : JPH::CastConvexVsTriangles
{
    using CastConvexVsTriangles::CastConvexVsTriangles;
    bool over() const { return mCollector.ShouldEarlyOut(); }
};

struct BallWay : JPH::CastSphereVsTriangles
{
    using CastSphereVsTriangles::CastSphereVsTriangles;
    bool over() const { return mCollector.ShouldEarlyOut(); }
};

template <typename Touch>
void touch_level(const JPH::Shape* body, const JPH::Shape* level, JPH::Vec3Arg body_scale, JPH::Vec3Arg level_scale,
    JPH::Mat44Arg body_place, JPH::Mat44Arg level_place, const JPH::SubShapeIDCreator& body_id,
    const JPH::SubShapeIDCreator& level_id, const JPH::CollideShapeSettings& settings, JPH::CollideShapeCollector& collector,
    const JPH::ShapeFilter& filter)
{
    Touch touch(static_cast<const typename Touch::Body*>(body), body_scale, level_scale, body_place, level_place, body_id.GetID(),
        settings, collector);
    meet_triangles(static_cast<const LevelShape*>(level)->level(), touch.reach(), level_id, true,
        [&](JPH::Vec3Arg a, JPH::Vec3Arg b, JPH::Vec3Arg c, const JPH::SubShapeID& id) {
            if (!filter.ShouldCollide(body, body_id.GetID(), level, id))
                return true;
            touch.Collide(a, b, c, every_edge, id);
            return !touch.over();
        });
}

template <typename Way>
void cross_level(const JPH::ShapeCast& cast, const JPH::ShapeCastSettings& settings, const JPH::Shape* level,
    JPH::Vec3Arg level_scale, const JPH::ShapeFilter& filter, JPH::Mat44Arg level_place, const JPH::SubShapeIDCreator& body_id,
    const JPH::SubShapeIDCreator& level_id, JPH::CastShapeCollector& collector)
{
    Way way(cast, settings, level_scale, level_place, body_id, collector);
    JPH::AABox swept = cast.mShapeWorldBounds;
    swept.ExpandBy(JPH::Vec3::sReplicate(settings.mExtraConvexRadius));
    JPH::AABox end = swept;
    end.Translate(cast.mDirection);
    swept.Encapsulate(end);
    // What is passable to others may hold the body that asks: an unseen ramp over stairs, the ice of the season.
    const bool by_rules = dynamic_cast<const GroundFilter*>(&filter);
    meet_triangles(static_cast<const LevelShape*>(level)->level(), swept, level_id, by_rules,
        [&](JPH::Vec3Arg a, JPH::Vec3Arg b, JPH::Vec3Arg c, const JPH::SubShapeID& id) {
            if (by_rules && !filter.ShouldCollide(cast.mShape, body_id.GetID(), level, id))
                return true;
            way.Cast(a, b, c, every_edge, id);
            return !way.over();
        });
}
} // namespace

LevelShape::LevelShape(const CDB::MODEL& level) : Shape(JPH::EShapeType::User1, sub_type), m_level(level) {}

u32 LevelShape::triangle_of(const JPH::SubShapeID& id)
{
    JPH::SubShapeID rest;
    return id.PopID(triangle_id_bits, rest);
}

void LevelShape::register_type()
{
    using JPH::CollisionDispatch;
    constexpr JPH::EShapeSubType own = sub_type;
    for (const JPH::EShapeSubType convex : JPH::sConvexSubShapeTypes)
    {
        CollisionDispatch::sRegisterCollideShape(convex, own, touch_level<ConvexTouch>);
        CollisionDispatch::sRegisterCastShape(convex, own, cross_level<ConvexWay>);
        CollisionDispatch::sRegisterCollideShape(own, convex, CollisionDispatch::sReversedCollideShape);
        CollisionDispatch::sRegisterCastShape(own, convex, CollisionDispatch::sReversedCastShape);
    }
    CollisionDispatch::sRegisterCollideShape(JPH::EShapeSubType::Sphere, own, touch_level<BallTouch>);
    CollisionDispatch::sRegisterCastShape(JPH::EShapeSubType::Sphere, own, cross_level<BallWay>);
}

JPH::AABox LevelShape::GetLocalBounds() const { return JPH::AABox(JPH::Vec3::sZero(), level_reach); }

JPH::uint LevelShape::GetSubShapeIDBitsRecursive() const { return triangle_id_bits; }

const JPH::PhysicsMaterial* LevelShape::GetMaterial(const JPH::SubShapeID&) const { return JPH::PhysicsMaterial::sDefault; }

JPH::uint64 LevelShape::GetSubShapeUserData(const JPH::SubShapeID& triangle) const
{
    return m_level.get_tris()[triangle_of(triangle)].face.material;
}

JPH::Vec3 LevelShape::GetSurfaceNormal(const JPH::SubShapeID& triangle, JPH::Vec3Arg) const
{
    const JPH::Vec3 a = corner_of(m_level, triangle, 0);
    return (corner_of(m_level, triangle, 1) - a).Cross(corner_of(m_level, triangle, 2) - a).NormalizedOr(JPH::Vec3::sAxisY());
}

float LevelShape::over(const JPH::SubShapeID& triangle, JPH::Vec3Arg point) const
{
    return (point - corner_of(m_level, triangle, 0)).Dot(GetSurfaceNormal(triangle, point));
}

void LevelShape::GetSupportingFace(
    const JPH::SubShapeID& triangle, JPH::Vec3Arg, JPH::Vec3Arg, JPH::Mat44Arg place, SupportingFace& face) const
{
    for (u32 corner = 0; corner < 3; ++corner)
        face.push_back(place * corner_of(m_level, triangle, corner));
}

bool LevelShape::CastRay(const JPH::RayCast& ray, const JPH::SubShapeIDCreator& id, JPH::RayCastResult& hit) const
{
    bool found = false;
    meet_ray(m_level, ray, true, id, [&](float fraction, const JPH::SubShapeID& triangle) {
        if (fraction < hit.mFraction)
        {
            hit.mFraction = fraction;
            hit.mSubShapeID2 = triangle;
            found = true;
        }
        return hit.mFraction > 0.f;
    });
    return found;
}

void LevelShape::CastRay(const JPH::RayCast& ray, const JPH::RayCastSettings& settings, const JPH::SubShapeIDCreator& id,
    JPH::CastRayCollector& collector, const JPH::ShapeFilter& filter) const
{
    if (!filter.ShouldCollide(this, id.GetID()))
        return;
    const bool both_sides = settings.mBackFaceModeTriangles == JPH::EBackFaceMode::CollideWithBackFaces;
    meet_ray(m_level, ray, both_sides, id, [&](float fraction, const JPH::SubShapeID& triangle) {
        if (fraction < collector.GetEarlyOutFraction())
        {
            JPH::RayCastResult hit;
            hit.mBodyID = JPH::TransformedShape::sGetBodyID(collector.GetContext());
            hit.mFraction = fraction;
            hit.mSubShapeID2 = triangle;
            collector.AddHit(hit);
        }
        return !collector.ShouldEarlyOut();
    });
}

LevelShape::Stats LevelShape::GetStats() const { return Stats(sizeof(*this), JPH::uint(m_level.get_tris_count())); }

void LevelShape::GetSubmergedVolume(
    JPH::Mat44Arg, JPH::Vec3Arg, const JPH::Plane&, float& total, float& submerged, JPH::Vec3& center) const
{
    total = submerged = 0.f;
    center = JPH::Vec3::sZero();
}
} // namespace Solver
