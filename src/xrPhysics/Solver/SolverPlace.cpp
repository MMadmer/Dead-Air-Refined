// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverInside.h"
#include "SolverShape.h"

#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/RayCast.h>

#include <array>

namespace Solver
{
namespace
{
constexpr u32 most_moves = 16;
constexpr u32 most_planes = 8;
constexpr float placed_depth = 0.005f; // what is no deeper stands on it
constexpr float one_plane = 0.999f; // the cosine between normals taken for one

// The deepest of what holds a shape, each direction once.
class Holding final : public JPH::CollideShapeCollector
{
public:
    struct Plane
    {
        JPH::Vec3 out;
        float depth;
    };

    void AddHit(const JPH::CollideShapeResult& hit) override
    {
        const Plane found{-hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero()), hit.mPenetrationDepth};
        if (found.depth <= 0.f || found.out == JPH::Vec3::sZero())
            return;
        const auto alike = [&found](const Plane& plane) { return plane.out.Dot(found.out) > one_plane; };
        const auto end = m_planes.begin() + m_count;
        auto place = std::find_if(m_planes.begin(), end, alike);
        if (place == end)
        {
            if (m_count < most_planes)
                ++m_count;
            else
            {
                place = std::ranges::min_element(m_planes, {}, &Plane::depth);
                if (place->depth >= found.depth)
                    return;
            }
        }
        else if (place->depth >= found.depth)
            return;
        *place = found;
    }

    float depth() const
    {
        float deepest = 0.f;
        for (const Plane& plane : planes())
            deepest = std::max(deepest, plane.depth);
        return deepest;
    }

    // The shortest way out of all the planes, or between them where they leave none.
    JPH::Vec3 way_out() const
    {
        JPH::Vec3 way = JPH::Vec3::sZero();
        for (u32 pass = 0; pass < most_planes; ++pass)
            for (const Plane& plane : planes())
                way += std::max(0.f, plane.depth - way.Dot(plane.out)) * plane.out;
        return way;
    }

private:
    std::span<const Plane> planes() const { return {m_planes.data(), m_count}; }

    std::array<Plane, most_planes> m_planes{};
    u32 m_count{};
};
} // namespace

bool World::overlap(BodyId one, BodyId other) const
{
    const JPH::Body& body1 = m_inside->body(one);
    const JPH::Body& body2 = m_inside->body(other);
    if (!body1.GetWorldSpaceBounds().Overlaps(body2.GetWorldSpaceBounds()))
        return false;
    JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> any;
    JPH::CollisionDispatch::sCollideShapeVsShape(body1.GetShape(), body2.GetShape(), JPH::Vec3::sOne(), JPH::Vec3::sOne(),
        body1.GetCenterOfMassTransform(), body2.GetCenterOfMassTransform(), {}, {}, {}, any);
    return any.HadHit();
}

Placed World::find_place(const Placing& placing) const
{
    const Inside& in = *m_inside;
    const JPH::NarrowPhaseQuery& ask = in.system.GetNarrowPhaseQueryNoLock();
    const JPH::ObjectLayer layer = layer_of(placing.classes, placing.group);
    const auto trees = in.system.GetDefaultBroadPhaseLayerFilter(layer);
    const auto layers = in.system.GetDefaultLayerFilter(layer);
    const MeetsByRules others(placing.rules, nullptr, [](const JPH::Body&, const SPHContactRules& rules) { return !rules.ghost; });

    const JPH::ShapeRefC shape = shape_of(placing.parts, {});
    const Fmatrix& place = placing.place;
    const JPH::Vec3 from = to_jolt(place.c);
    const JPH::Quat turn = turn_of(place.i, place.j, place.k);
    const JPH::Vec3 middle = from + turn * shape->GetCenterOfMass();
    const auto depth_at = [&](JPH::Vec3Arg shift) {
        Holding holding;
        ask.CollideShape(shape, JPH::Vec3::sOne(), JPH::Mat44::sRotationTranslation(turn, middle + shift), {}, middle, holding,
            trees, layers, others, GroundFilter(placing.rules, from + shift, true));
        return holding;
    };

    Holding holding = depth_at(JPH::Vec3::sZero());
    JPH::Vec3 shift = JPH::Vec3::sZero(), best = shift;
    float least = holding.depth();
    for (u32 move = 0; move < most_moves && holding.depth() >= placed_depth; ++move)
    {
        const JPH::Vec3 next = shift + holding.way_out();
        // The middle of the forms was on the right side of every wall and stays there.
        if (!next.IsClose(JPH::Vec3::sZero(), _sqr(placed_depth)))
        {
            JPH::RayCastResult wall;
            if (ask.CastRay(JPH::RRayCast{middle, next}, wall, trees, layers, others))
                break;
        }
        shift = next;
        holding = depth_at(shift);
        if (holding.depth() < least)
        {
            least = holding.depth();
            best = shift;
        }
    }
    return {to_engine(best), least};
}
} // namespace Solver
