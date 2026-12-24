// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shapes of a skeleton's bones under rays: what the collider answers against every shape asked by itself.
#include "xrCore/xrCore.h"

#include "xrEngine/SkeletonCollider.h"
#include "xrCDB/xr_collide_defs.h"

#include "check.h"

#include <algorithm>
#include <vector>

namespace
{
Fvector within(tests::Random& random, float size) { return {random(-size, size), random(-size, size), random(-size, size)}; }

Fvector some_way(tests::Random& random)
{
    for (;;)
    {
        const Fvector v = within(random, 1.f);
        if (const float length = v.magnitude(); length > 0.2f)
            return Fvector().mul(v, 1.f / length);
    }
}

Fmatrix some_place(tests::Random& random, float size)
{
    Fmatrix place;
    place.setHPB(random(-PI, PI), random(-PI, PI), random(-PI, PI));
    place.c = within(random, size);
    return place;
}

// A body of as many bones: boxes, balls and cylinders within a metre of its middle, some of them not for hits.
struct Body
{
    std::vector<SBoneShape> bones;
    std::vector<Fmatrix> places;
    Fmatrix place;
    SkeletonCollider collider;

    Body(tests::Random& random, u32 count, float scale) : bones(count), places(count), place(some_place(random, 200.f))
    {
        for (u32 bone = 0; bone < count; ++bone)
        {
            SBoneShape& shape = bones[bone];
            shape.type = u16(SBoneShape::stBox + bone % 3);
            shape.flags.set(SBoneShape::sfNoPickable, random.below(8) == 0);
            shape.box.xform_set(some_place(random, 0.1f));
            shape.box.m_halfsize = {random(0.02f, 0.3f), random(0.02f, 0.3f), random(0.02f, 0.3f)};
            shape.sphere.set(within(random, 0.1f), random(0.03f, 0.3f));
            shape.cylinder.m_center = within(random, 0.1f);
            shape.cylinder.m_direction = some_way(random);
            shape.cylinder.m_height = random(0.05f, 0.6f);
            shape.cylinder.m_radius = random(0.02f, 0.2f);
            Fmatrix size;
            size.scale(scale, scale, scale);
            places[bone].mul_43(some_place(random, 1.f), size);
            collider.add(u16(bone), shape);
        }
        stand();
    }

    void stand()
    {
        for (u32 i = 0; i < collider.shapes().size(); ++i)
        {
            const u16 bone = collider.shapes()[i].elem_id;
            collider.place(i, bones[bone], places[bone], place);
        }
        collider.settle();
    }

    // Every shape by itself, in the order of the bones.
    void each(const collide::ray_defs& ray, collide::rq_results& found) const
    {
        for (const SkeletonCollider::Shape& shape : collider.shapes())
        {
            float range = ray.range;
            if (!shape.valid() || !shape.ray(ray.start, ray.dir, range, ray.flags & CDB::OPT_CULL))
                continue;
            found.append_result(nullptr, range, shape.elem_id, ray.flags & CDB::OPT_ONLYNEAREST);
            if (ray.flags & CDB::OPT_ONLYFIRST)
                return;
        }
    }
};
} // namespace

TEST(collider, a_ray_meets_what_every_shape_meets)
{
    tests::Random random{20261224};
    u32 hits = 0, asked = 0;
    for (u32 body_number = 0; body_number < 60; ++body_number)
    {
        const Body body(random, 1 + random.below(60), body_number % 4 ? 1.f : random(0.5f, 1.5f));
        for (u32 i = 0; i < 600; ++i)
        {
            // From inside the body, from beside it and from afar.
            const float away = i % 3 ? i % 3 == 1 ? 3.f : 150.f : 0.5f;
            const Fvector start = Fvector().mad(body.place.c, some_way(random), random(0.f, away));
            Fvector dir = Fvector().add(body.place.c, within(random, 1.5f)).sub(start);
            if (dir.square_magnitude() < 0.01f)
                continue;
            dir.normalize();
            if (i % 50 == 0)
                dir = {0.f, i % 100 ? 1.f : -1.f, 0.f};
            for (const u32 flags : {0u, u32(CDB::OPT_CULL), u32(CDB::OPT_ONLYNEAREST), u32(CDB::OPT_ONLYNEAREST | CDB::OPT_CULL), u32(CDB::OPT_ONLYFIRST)})
            {
                const collide::ray_defs ray(start, dir, random(0.1f, away + 2.f), flags, collide::rqtObject);
                collide::rq_results by_each, by_collider;
                body.each(ray, by_each);
                const bool met = body.collider.ray(ray, nullptr, by_collider);
                CHECK(met == (by_each.r_count() != 0));
                CHECK(by_collider.r_count() == by_each.r_count(), "%d, not %d", by_collider.r_count(), by_each.r_count());
                for (int hit = 0; hit < std::min(by_collider.r_count(), by_each.r_count()); ++hit)
                {
                    const collide::rq_result &a = by_collider.r_begin()[hit], &b = by_each.r_begin()[hit];
                    CHECK(a.element == b.element && a.range == b.range, "bone %d at %g, not %d at %g", a.element, a.range, b.element, b.range);
                }
                hits += met;
                ++asked;
            }
        }
    }
    CHECK(hits > asked / 50 && hits < asked, "%u of %u rays met something", hits, asked);
}

// The edge between a cap and the wall belongs to both: a ray at it goes no further, whichever of them rounding leaves it to.
TEST(collider, a_ray_at_the_rim_of_a_cylinder_goes_no_further)
{
    tests::Random random{20261225};
    u32 met = 0;
    constexpr u32 rays = 200000;
    for (u32 i = 0; i < rays; ++i)
    {
        Fcylinder cylinder;
        cylinder.m_center = within(random, 2.f);
        cylinder.m_direction = some_way(random);
        cylinder.m_height = random(0.05f, 1.f);
        cylinder.m_radius = random(0.03f, 0.3f);
        Fvector up, right;
        Fvector::generate_orthonormal_basis(cylinder.m_direction, up, right);
        const float turn = random(0.f, PI_MUL_2);
        const Fvector rim = Fvector()
                                .mad(cylinder.m_center, cylinder.m_direction, (i % 2 ? .5f : -.5f) * cylinder.m_height)
                                .mad(up, cylinder.m_radius * std::cos(turn))
                                .mad(right, cylinder.m_radius * std::sin(turn));
        const Fvector start = Fvector().mad(cylinder.m_center, some_way(random), 5.f);
        const float far_off = start.distance_to(rim);
        float range = 10.f;
        if (cylinder.intersect(start, Fvector().sub(rim, start).normalize(), range) == Fcylinder::rpNone)
            continue;
        ++met;
        CHECK(range < far_off + 0.01f, "%g past the rim", range - far_off);
    }
    CHECK(met > rays / 2, "%u of %u", met, rays);
}

// The normal of a shape stands out of it: a ray from outside goes against the one where it meets the shape.
TEST(collider, a_normal_points_out)
{
    tests::Random random{5};
    u32 hits = 0;
    for (u32 i = 0; i < 3000; ++i)
    {
        Body body(random, 3, 1.f);
        body.place.c = {0.f, 0.f, 0.f};
        body.stand();
        for (const SkeletonCollider::Shape& shape : body.collider.shapes())
        {
            CHECK(body.collider.find(shape.elem_id) == &shape);
            const Fvector start = Fvector().mad(shape.center(), some_way(random), 5.f);
            Fvector dir = Fvector().add(shape.center(), within(random, 0.05f)).sub(start);
            dir.normalize();
            float range = 10.f;
            if (!shape.ray(start, dir, range, true))
                continue;
            ++hits;
            const Fvector met = Fvector().mad(start, dir, range);
            Fvector normal = shape.normal(met);
            normal.normalize();
            CHECK(normal.dotproduct(dir) < 0.01f, "type %u: %g", shape.type, normal.dotproduct(dir));
        }
    }
    CHECK(hits > 1000, "%u hits", hits);
}

TEST(collider, a_bone_without_volume_takes_no_hits)
{
    tests::Random random{11};
    Body body(random, 1, 1.f);
    body.bones[0].flags.zero();
    body.bones[0].box.xform_set(Fmatrix().identity());
    body.collider.clear();
    body.collider.add(0, body.bones[0]);
    const Fmatrix whole = body.places[0];
    const auto hit = [&] {
        const Fvector middle = body.collider.shapes()[0].center();
        const Fvector start = Fvector().add(middle, Fvector{0.f, 5.f, 0.f});
        collide::rq_results found;
        return body.collider.ray({start, {0.f, -1.f, 0.f}, 10.f, 0, collide::rqtObject}, nullptr, found);
    };
    body.stand();
    CHECK(hit());

    Fmatrix flat;
    flat.scale(1.f, 0.f, 1.f);
    body.places[0].mul_43(whole, flat);
    body.stand();
    CHECK(!body.collider.shapes()[0].valid());
    CHECK(!hit());

    body.places[0] = whole;
    body.stand();
    CHECK(hit());

    body.collider.clear();
    collide::rq_results found;
    CHECK(!body.collider.ray({body.place.c, {0.f, 1.f, 0.f}, 10.f, 0, collide::rqtObject}, nullptr, found));
}
