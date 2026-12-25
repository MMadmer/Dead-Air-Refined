// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an eye finds (src/xrGame/creature/ai/perception): how much of the light gets through a level, and where on a body it looks.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrGame/creature/ai/perception/sight.h"

#include "check.h"

#include <algorithm>
#include <vector>

using namespace Perception;

namespace
{
constexpr u32 glass = 1, leaves = 2, brick = 3;

float test_through(u32 material)
{
    switch (material)
    {
    case glass: return 1.f;
    case leaves: return .5f;
    default: return 0.f;
    }
}

// Upright squares across the way, a triangle pair each, facing an eye that looks along +z.
struct Curtains
{
    CDB::MODEL model;

    explicit Curtains(const std::vector<std::pair<float, u32>>& curtains)
    {
        std::vector<Fvector> verts;
        std::vector<CDB::TRI> tris;
        for (const auto& [z, material] : curtains)
        {
            const u32 first = u32(verts.size());
            verts.insert(verts.end(), {{-5.f, -5.f, z}, {-5.f, 5.f, z}, {5.f, 5.f, z}, {5.f, -5.f, z}});
            for (const u32 corner : {1u, 2u})
            {
                CDB::TRI tri{};
                tri.verts[0] = first;
                tri.verts[1] = first + corner;
                tri.verts[2] = first + corner + 1;
                tri.face.material = u16(material);
                tris.push_back(tri);
            }
        }
        model.build(verts.data(), u32(verts.size()), tris.data(), u32(tris.size()));
    }

    float light(float range, float threshold, Eye::Wall& wall, bool ahead = true) const
    {
        // (Off the diagonal the two halves share.)
        const Fvector from{1.f, .3f, ahead ? 0.f : 20.f}, dir{0.f, 0.f, ahead ? 1.f : -1.f};
        return through_level(model, from, dir, range, {threshold, CDB::OPT_CULL}, &test_through, wall);
    }
};
} // namespace

TEST(perception, the_light_is_the_product_of_what_it_passes)
{
    const Curtains way({{2.f, glass}, {4.f, leaves}, {6.f, leaves}, {8.f, brick}});
    Eye::Wall wall{};
    CHECK_NEAR(way.light(3.f, .1f, wall), 1.f, 1e-6f);
    CHECK_NEAR(way.light(5.f, .1f, wall), .5f, 1e-6f);
    CHECK_NEAR(way.light(7.f, .1f, wall), .25f, 1e-6f);
    CHECK(!wall.known, "nothing opaque was met");
    CHECK(way.light(9.f, .1f, wall) == 0.f);
    CHECK(wall.known, "the brick is remembered");
    CHECK(way.light(9.f, .1f, wall) == 0.f, "and stops the next ray at once");
    CHECK_NEAR(way.light(7.f, .1f, wall), .25f, 1e-6f, "it stops nothing that ends before it");
}

TEST(perception, the_threshold_itself_is_still_a_sight)
{
    const Curtains way({{2.f, leaves}, {4.f, leaves}, {6.f, brick}});
    Eye::Wall wall{};
    CHECK_NEAR(way.light(3.f, .5f, wall), .5f, 1e-6f, "exactly the threshold");
    CHECK(way.light(5.f, .5f, wall) == 0.f, "less than it is nothing");
    CHECK(way.light(9.f, .25f, wall) == 0.f, "a wall behind a share that is just enough still counts");
}

TEST(perception, back_faces_count_only_when_they_are_asked_for)
{
    const Curtains way({{10.f, brick}});
    Eye::Wall wall{};
    const float front = way.light(15.f, .1f, wall), back = way.light(15.f, .1f, wall, false);
    CHECK((front == 0.f) != (back == 0.f), "one side of a face stops the light, the other does not");
}

TEST(perception, a_visited_ray_meets_what_a_queried_one_meets)
{
    tests::Random random{7};
    std::vector<Fvector> verts;
    std::vector<CDB::TRI> tris;
    for (u32 i = 0; i < 4000; ++i)
    {
        const Fvector middle{random(-40.f, 40.f), random(-40.f, 40.f), random(-40.f, 40.f)};
        CDB::TRI tri{};
        for (u32& vert : tri.verts)
        {
            vert = u32(verts.size());
            verts.push_back(Fvector().add(middle, Fvector{random(-3.f, 3.f), random(-3.f, 3.f), random(-3.f, 3.f)}));
        }
        tri.face.material = i % 3;
        tris.push_back(tri);
    }
    CDB::MODEL model;
    model.build(verts.data(), u32(verts.size()), tris.data(), u32(tris.size()));

    CDB::COLLIDER collider;
    u32 met = 0;
    for (u32 ray = 0; ray < 500; ++ray)
    {
        const Fvector from{random(-50.f, 50.f), random(-50.f, 50.f), random(-50.f, 50.f)};
        Fvector dir{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)};
        dir.normalize();
        const u32 mode = ray & 1 ? CDB::OPT_CULL : CDB::OPT_FULL_TEST;
        const float range = random(1.f, 90.f);

        collider.ray_query(mode, &model, from, dir, range);
        std::vector<u32> queried, visited;
        for (const CDB::RESULT& hit : *collider.r_get())
            queried.push_back(u32(hit.id));
        CDB::ray_visit(
            mode, model, from, dir, range,
            [](void* context, const CDB::RAY_HIT& hit) {
                static_cast<std::vector<u32>*>(context)->push_back(hit.id);
                return true;
            },
            &visited);
        std::sort(queried.begin(), queried.end());
        std::sort(visited.begin(), visited.end());
        CHECK(queried == visited, "ray %u", ray);
        met += u32(visited.size());

        u32 first = 0;
        CDB::ray_visit(
            mode, model, from, dir, range,
            [](void* context, const CDB::RAY_HIT&) {
                ++*static_cast<u32*>(context);
                return false;
            },
            &first);
        CHECK(first == (visited.empty() ? 0u : 1u), "an ended visit ends");

        // The nearest is the nearest of all it meets, and of those it does not go through.
        for (const u32 passes : {u32(-1), 1u})
        {
            const CDB::RESULT* near_one = nullptr;
            for (const CDB::RESULT& hit : *collider.r_get())
                if (hit.face.material != passes && (!near_one || hit.range < near_one->range))
                    near_one = &hit;
            CDB::RAY_HIT found{};
            const bool any = CDB::ray_nearest(
                mode, model, from, dir, range,
                [](const void* context, u32 material) { return material != *static_cast<const u32*>(context); }, &passes,
                found);
            CHECK(any == (near_one != nullptr), "ray %u", ray);
            CHECK(!any || (found.id == u32(near_one->id) && found.range == near_one->range), "ray %u", ray);
        }
    }
    CHECK(met > 100, "the rays met %u", met);
}

TEST(perception, a_look_falls_on_the_surface_of_a_bone)
{
    RandomStream random(3);
    SBoneShape shape{};

    shape.type = SBoneShape::stSphere;
    shape.sphere.P.set(1.f, 2.f, 3.f);
    shape.sphere.R = .25f;
    CHECK_NEAR(shape_weight(shape), 4.f * PI * .0625f, 1e-4f);
    for (u32 i = 0; i < 200; ++i)
        CHECK_NEAR(shape_point(shape, random).distance_to(shape.sphere.P), .25f, 1e-4f);

    shape.type = SBoneShape::stCylinder;
    shape.cylinder.m_center.set(0.f, 1.f, 0.f);
    shape.cylinder.m_direction.set(0.f, 0.f, 1.f);
    shape.cylinder.m_height = 1.f;
    shape.cylinder.m_radius = .2f;
    u32 ends[2]{};
    for (u32 i = 0; i < 2000; ++i)
    {
        const Fvector at = shape_point(shape, random).sub(shape.cylinder.m_center);
        const float out = _sqrt(at.x * at.x + at.y * at.y);
        const bool on_end = _abs(_abs(at.z) - .5f) < 1e-4f;
        CHECK(out < .2f + 1e-4f && _abs(at.z) < .5f + 1e-4f);
        CHECK(on_end || _abs(out - .2f) < 1e-4f, "neither the side nor an end");
        if (on_end)
            ++ends[at.z > 0.f];
    }
    CHECK(ends[0] > 80 && ends[1] > 80, "both ends are looked at: %u, %u", ends[0], ends[1]);

    shape.type = SBoneShape::stBox;
    shape.box.m_rotate.identity();
    shape.box.m_translate.set(0.f, 0.f, 0.f);
    shape.box.m_halfsize.set(.1f, .3f, .2f);
    CHECK_NEAR(shape_weight(shape), 2.f * (.1f * .5f + .06f), 1e-5f);
    for (u32 i = 0; i < 200; ++i)
    {
        Fvector at = shape_point(shape, random);
        at.div(shape.box.m_halfsize);
        CHECK_NEAR(at.magnitude(), 1.f, 1e-3f, "the ellipsoid in the box");
    }

    shape.flags.set(SBoneShape::sfNoPickable, TRUE);
    CHECK(shape_weight(shape) == 0.f);
}

TEST(perception, a_large_bone_is_looked_at_more)
{
    const BodyPart parts[]{{nullptr, 0, 1.f}, {nullptr, 1, 4.f}, {nullptr, 2, 10.f}};
    u32 falls[3]{};
    for (u32 eye = 0; eye < 100; ++eye)
        for (u32 turn = 0; turn < 100; ++turn)
        {
            RandomStream random = random_of(eye, turn);
            ++falls[pick_part(parts, 3, random).bone];
        }
    CHECK_NEAR(falls[0] / 10000.f, .1f, .02f);
    CHECK_NEAR(falls[1] / 10000.f, .3f, .02f);
    CHECK_NEAR(falls[2] / 10000.f, .6f, .02f);

    RandomStream first = random_of(12, 7), again = random_of(12, 7);
    CHECK(first.randI(30000) == again.randI(30000), "the same eye and turn, the same throw");
}

// Uneven ground, houses, and crowns that let half of the light through; eyes and bodies a man's height above the ground.
TEST(perception_bench, rays)
{
    constexpr u32 side = 400;
    constexpr float cell = 1.f, half = side * cell * .5f;
    constexpr u32 eyes = 100, bodies = 200;
    tests::Random random{11};
    std::vector<Fvector> verts;
    std::vector<CDB::TRI> tris;
    const auto add = [&](u32 a, u32 b, u32 c, u32 material) {
        CDB::TRI tri{};
        tri.verts[0] = a;
        tri.verts[1] = b;
        tri.verts[2] = c;
        tri.face.material = u16(material);
        tris.push_back(tri);
    };
    const auto height = [](float x, float z) { return 2.f * _sin(x * .05f) * _cos(z * .04f); };

    for (u32 z = 0; z <= side; ++z)
        for (u32 x = 0; x <= side; ++x)
        {
            const float at_x = x * cell - half, at_z = z * cell - half;
            verts.push_back({at_x, height(at_x, at_z), at_z});
        }
    for (u32 z = 0; z < side; ++z)
        for (u32 x = 0; x < side; ++x)
        {
            const u32 corner = z * (side + 1) + x;
            add(corner, corner + side + 1, corner + side + 2, brick);
            add(corner, corner + side + 2, corner + 1, brick);
        }
    for (u32 house = 0; house < 60; ++house)
    {
        const float x = random(-half, half), z = random(-half, half), width = random(4.f, 12.f), depth = random(4.f, 12.f);
        const u32 first = u32(verts.size());
        for (const float y : {height(x, z) - 3.f, height(x, z) + 6.f})
            verts.insert(verts.end(), {{x, y, z}, {x + width, y, z}, {x + width, y, z + depth}, {x, y, z + depth}});
        for (u32 wall = 0; wall < 4; ++wall)
        {
            const u32 next = (wall + 1) % 4;
            add(first + wall, first + next, first + next + 4, brick);
            add(first + wall, first + next + 4, first + wall + 4, brick);
        }
    }
    for (u32 leaf = 0; leaf < 150000; ++leaf)
    {
        const float x = random(-half, half), z = random(-half, half);
        const Fvector middle{x, height(x, z) + random(1.f, 8.f), z};
        for (u32 corner = 0; corner < 3; ++corner)
            verts.push_back(Fvector().add(middle, Fvector{random(-.4f, .4f), random(-.4f, .4f), random(-.4f, .4f)}));
        add(u32(verts.size()) - 3, u32(verts.size()) - 2, u32(verts.size()) - 1, leaves);
    }
    CDB::MODEL model;
    model.build(verts.data(), u32(verts.size()), tris.data(), u32(tris.size()));

    const auto places = [&](u32 count) {
        std::vector<Fvector> found;
        while (found.size() < count)
        {
            const float x = random(-75.f, 75.f), z = random(-75.f, 75.f);
            found.push_back({x, height(x, z) + 1.6f, z});
        }
        return found;
    };
    const std::vector<Fvector> from = places(eyes), to = places(bodies);

    std::vector<Eye::Wall> walls;
    std::vector<u32> seen(eyes);
    const auto look = [&](size_t eye) {
        u32 sights = 0;
        for (u32 body = 0; body < bodies; ++body)
        {
            Fvector dir;
            dir.sub(to[body], from[eye]);
            const float range = dir.magnitude();
            const Watcher::Rays rays{.05f, CDB::OPT_CULL};
            Eye::Wall& wall = walls[eye * bodies + body];
            sights += through_level(model, from[eye], dir.div(range), range, rays, &test_through, wall) > 0.f;
        }
        seen[eye] = sights;
    };
    const auto time = [&](const char* name, bool remembered, auto&& pass) {
        double best = 1e9;
        walls.assign(eyes * bodies, {});
        for (u32 turn = 0; turn < 7; ++turn)
        {
            if (!remembered)
                walls.assign(eyes * bodies, {});
            const tests::Stopwatch watch;
            pass();
            best = std::min(best, watch.ms());
        }
        printf("    %-32s %6.2f us a ray, %7.2f ms for all\n", name, best * 1e3 / (eyes * bodies), best);
    };
    const auto alone = [&] {
        for (u32 eye = 0; eye < eyes; ++eye)
            look(eye);
    };
    const auto together = [&] { TaskScheduler->ForEachIndex("eyes", eyes, look); };

    time("one thread, no wall known", false, alone);
    const std::vector<u32> expected = seen;
    time("one thread, the walls remembered", true, alone);
    CHECK(seen == expected, "a remembered wall changes no answer");
    time("all threads, no wall known", false, together);
    CHECK(seen == expected, "nor do the threads");
    time("all threads, walls remembered", true, together);
    CHECK(seen == expected);

    u32 sights = 0;
    for (const u32 count : seen)
        sights += count;
    printf("    %u triangles, %u eyes, %u bodies, %u sights\n", u32(tris.size()), eyes, bodies, sights);
}
