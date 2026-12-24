// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The octree of the level's objects (xrCDB/ISpatial.h): its answers are those of the released engine, in one order, while other
// threads ask and things move.

#include "xrCore/xrCore.h"

#include "xrCDB/Frustum.h"
#include "xrCDB/ISpatial.h"
#include "xrCore/Memory/Scratch.h"

#include "check.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
using Found = xr_vector<ISpatial*>;

struct Thing final : SpatialBase
{
    u32 id;
    Thing(SpatialIndex& space, u32 id_) : SpatialBase(space), id(id_) {}
};

struct Query
{
    u32 mask;
    Fvector center, size, dir;
    float range;
    CFrustum frustum;
};

// A level of 800 x 150 x 800 metres with what a real one holds: lights, creatures, zones as large as a village and the
// small things that lie about.
struct Scene
{
    SpatialIndex space{"test"};
    tests::Random random{20261223};
    std::vector<std::unique_ptr<Thing>> things;
    std::unordered_map<const ISpatial*, u32> id_of;
    Found found;

    Fvector place() { return {random(-400.f, 400.f), random(-60.f, 90.f), random(-400.f, 400.f)}; }

    explicit Scene(u32 count)
    {
        for (u32 id = 0; id < count; ++id)
        {
            Thing& thing = *things.emplace_back(std::make_unique<Thing>(space, id));
            const u32 kind = id % 100;
            float radius;
            if (kind < 8)
                thing.spatial.type = STYPE_LIGHTSOURCE, radius = random(3.f, 25.f);
            else if (kind < 16)
                thing.spatial.type = STYPE_LIGHTSOURCEHEMI, radius = random(2.f, 9.f);
            else if (kind < 19)
                thing.spatial.type = STYPE_COLLIDEABLE | STYPE_SHAPE, radius = random(30.f, 150.f);
            else if (kind < 24)
                thing.spatial.type = STYPE_RENDERABLE | STYPE_COLLIDEABLE | STYPE_VISIBLEFORAI | STYPE_REACTTOSOUND,
                radius = random(0.8f, 1.4f);
            else if (kind < 40)
                thing.spatial.type = STYPE_RENDERABLE | STYPE_COLLIDEABLE | STYPE_OBSTACLE, radius = random(0.5f, 4.f);
            else if (kind < 50)
                thing.spatial.type = STYPE_RENDERABLE, radius = random(0.f, 3.f);
            else
                thing.spatial.type = STYPE_RENDERABLE | STYPE_COLLIDEABLE | STYPE_VISIBLEFORAI, radius = random(0.1f, 0.6f);
            thing.spatial.sphere.set(place(), radius);
            thing.spatial_register();
            id_of[&thing] = id;
        }
    }

    // One frame of the life of a level: a tenth walks, a few appear and vanish, a few change what they are.
    void live()
    {
        walk();
        for (u32 i = 0; i < things.size() / 100; ++i)
        {
            things[random.below(u32(things.size()))]->spatial_unregister();
            Thing& back = *things[random.below(u32(things.size()))];
            back.spatial.sphere.P = place();
            back.spatial_register();
            back.spatial_move();
            things[random.below(u32(things.size()))]->spatial.type ^= STYPE_VISIBLEFORAI;
        }
        space.update();
    }

    void walk()
    {
        for (u32 i = 0; i < things.size() / 10; ++i)
        {
            Thing& thing = *things[random.below(u32(things.size()))];
            Fvector step{random(-2.f, 2.f), random(-0.2f, 0.2f), random(-2.f, 2.f)};
            Fvector to;
            to.add(thing.spatial.sphere.P, step);
            clamp(to.x, -400.f, 400.f);
            clamp(to.y, -60.f, 90.f);
            clamp(to.z, -400.f, 400.f);
            thing.spatial.sphere.P = to;
            thing.spatial_move();
        }
    }

    Query query()
    {
        static constexpr u32 masks[]{STYPE_RENDERABLE, STYPE_LIGHTSOURCE, STYPE_COLLIDEABLE, STYPE_VISIBLEFORAI, STYPE_REACTTOSOUND,
            STYPE_COLLIDEABLE | STYPE_OBSTACLE, STYPE_RENDERABLE | STYPE_LIGHTSOURCE, STYPE_COLLIDEABLE | STYPE_SHAPE};
        Query q;
        q.mask = masks[random.below(std::size(masks))];
        q.center = place();
        const float size = random.below(4) ? random(0.1f, 12.f) : random(12.f, 150.f);
        q.size = {size, size * random(0.2f, 1.f), size};
        do
            q.dir = {random(-1.f, 1.f), random(-0.3f, 0.3f), random(-1.f, 1.f)};
        while (q.dir.square_magnitude() < 0.01f);
        q.dir.normalize();
        q.range = random.below(4) ? random(1.f, 80.f) : random(80.f, 1000.f);
        Fmatrix view, project, both;
        view.build_camera_dir(q.center, q.dir, Fvector{0.f, 1.f, 0.f});
        project.build_projection(deg2rad(random(20.f, 80.f)), 0.6f, 0.2f, q.range);
        both.mul(project, view);
        q.frustum.CreateFromMatrix(both, FRUSTUM_P_ALL);
        return q;
    }

    const Found& box(const Query& q) { return space.q_box(found, q.mask, q.center, q.size), found; }
    const Found& sphere(const Query& q) { return space.q_sphere(found, q.mask, q.center, q.size.x), found; }
    const Found& ray(const Query& q) { return space.q_ray(found, q.mask, q.center, q.dir, q.range), found; }
    const Found& frustum(const Query& q) { return space.q_frustum(found, q.mask, q.frustum), found; }
};

// What a run of queries found: how many things and a hash of their ids, each query's in the order of the ids.
struct Digest
{
    u32 count{};
    u32 hash{2166136261u};
    std::vector<u32> ids;

    void add(const Scene& scene, const Found& found)
    {
        ids.clear();
        for (const ISpatial* item : found)
            ids.push_back(scene.id_of.at(item));
        std::sort(ids.begin(), ids.end());
        count += u32(ids.size());
        ids.push_back(~0u);
        for (const u32 id : ids)
            hash = (hash ^ id) * 16777619u;
    }
};
} // namespace

// The golden is what the loose octree of the released engines answered over the same life of the same level.
TEST(spatial, the_answers_of_the_octree)
{
    Scene scene(3000);
    std::string text;
    for (u32 round = 0; round < 40; ++round)
    {
        Digest digests[4];
        for (u32 i = 0; i < 60; ++i)
        {
            const Query q = scene.query();
            digests[0].add(scene, scene.box(q));
            digests[1].add(scene, scene.sphere(q));
            digests[2].add(scene, scene.ray(q));
            digests[3].add(scene, scene.frustum(q));
        }
        char line[160];
        for (u32 kind = 0; kind < 4; ++kind)
        {
            static constexpr const char* names[]{"box", "sphere", "ray", "frustum"};
            snprintf(line, sizeof(line), "%u %s %u %08x\n", round, names[kind], digests[kind].count, digests[kind].hash);
            text += line;
        }
        scene.live();
    }
    tests::golden("spatial_answers.txt", text);
}

TEST(spatial, an_index_stays_whole)
{
    Scene scene(2000);
    for (u32 frame = 0; frame < 200; ++frame)
    {
        scene.live();
        if (frame % 20 == 0)
            CHECK(scene.space.consistent(), "after %u frames", frame);
    }
    CHECK(scene.space.consistent());
    scene.things.clear();
    CHECK(scene.space.counts().things == 0);
    CHECK(scene.space.consistent());
}

// Every answer is in the order the things were registered in, whatever the boxes over them.
TEST(spatial, answers_come_in_the_order_of_registration)
{
    SpatialIndex space{"test"};
    tests::Random random{7};
    std::vector<std::unique_ptr<Thing>> things;
    for (u32 id = 0; id < 500; ++id)
    {
        Thing& thing = *things.emplace_back(std::make_unique<Thing>(space, id));
        thing.spatial.type = id % 3 ? STYPE_RENDERABLE : STYPE_RENDERABLE | STYPE_LIGHTSOURCE;
        thing.spatial.sphere.set({random(-50.f, 50.f), random(-50.f, 50.f), random(-50.f, 50.f)}, random(0.1f, 30.f));
        thing.spatial_register();
    }
    Found found;
    for (u32 frame = 0; frame < 4; ++frame)
    {
        space.q_box(found, STYPE_RENDERABLE, {0.f, 0.f, 0.f}, {60.f, 60.f, 60.f});
        CHECK(found.size() == things.size(), "%zu found", found.size());
        CHECK(std::is_sorted(found.begin(), found.end(),
            [](const ISpatial* a, const ISpatial* b) { return dynamic_cast<const Thing*>(a)->id < dynamic_cast<const Thing*>(b)->id; }));
        const ScratchScope scratch;
        ScratchVector<ISpatial*> listed(scratch);
        space.q_box(listed, STYPE_RENDERABLE, {0.f, 0.f, 0.f}, {60.f, 60.f, 60.f});
        CHECK(std::equal(found.begin(), found.end(), listed.begin(), listed.end()), "any list is filled alike");
        for (const auto& thing : things)
        {
            thing->spatial.sphere.P.x = random(-50.f, 50.f);
            thing->spatial_move();
        }
        space.update();
    }
}

// The things of a ray in the order it comes to them are the things it finds.
TEST(spatial, a_ray_comes_to_the_nearest_first)
{
    Scene scene(3000);
    xr_vector<SpatialIndex::Met> met;
    size_t total = 0;
    for (u32 i = 0; i < 2000; ++i)
    {
        const Query q = scene.query();
        scene.space.q_ray(met, q.mask, q.center, q.dir, q.range);
        CHECK(std::is_sorted(met.begin(), met.end(), [](const auto& a, const auto& b) { return a.at < b.at; }));
        Found things;
        for (const SpatialIndex::Met& one : met)
        {
            const Fsphere& sphere = one.thing->GetSpatialData().sphere;
            const bool within = q.center.distance_to(sphere.P) <= sphere.R + 0.05f;
            const float reached = Fvector().mad(q.center, q.dir, one.at).distance_to(sphere.P);
            CHECK(one.at == 0.f ? within : std::fabs(reached - sphere.R) < 0.05f + 1e-3f * q.range, "%g at %g", reached, one.at);
            things.push_back(one.thing);
        }
        Found found = scene.ray(q);
        std::ranges::sort(found);
        std::ranges::sort(things);
        CHECK(found == things, "%zu, not %zu", things.size(), found.size());
        total += found.size();
    }
    CHECK(total > 1000, "%zu found", total);
}

TEST(spatial, a_place_that_is_none_changes_nothing)
{
    SpatialIndex space{"test"};
    Thing thing(space, 0);
    thing.spatial.type = STYPE_RENDERABLE;
    thing.spatial.sphere.set({10.f, 0.f, 0.f}, 1.f);
    thing.spatial_register();
    Found found;
    const auto at = [&](float x) { return space.q_sphere(found, STYPE_RENDERABLE, {x, 0.f, 0.f}, 1.f), found.size(); };
    CHECK(at(10.f) == 1);

    const float none = std::numeric_limits<float>::quiet_NaN(), endless = std::numeric_limits<float>::infinity();
    for (const Fsphere& bad : {Fsphere{{none, 0.f, 0.f}, 1.f}, Fsphere{{0.f, endless, 0.f}, 1.f}, Fsphere{{0.f, 0.f, 0.f}, none}})
    {
        thing.spatial.sphere = bad;
        thing.spatial_move();
        CHECK(at(10.f) == 1);
        CHECK(thing.spatial.sphere.P.x == 10.f && thing.spatial.sphere.R == 1.f, "the thing says where it is found");
    }
    thing.spatial.sphere.P.x = 20.f;
    thing.spatial_move();
    CHECK(at(10.f) == 0);
    CHECK(at(20.f) == 1);

    // Registered at no place, found once it has one.
    Thing late(space, 1);
    late.spatial.type = STYPE_RENDERABLE;
    late.spatial.sphere.set({none, none, none}, 1.f);
    late.spatial_register();
    CHECK(space.counts().things == 1);
    CHECK(space.consistent());
    late.spatial.sphere.set({30.f, 0.f, 0.f}, 1.f);
    late.spatial_move();
    CHECK(at(30.f) == 1);
    late.spatial_unregister();
    CHECK(at(30.f) == 0);
    CHECK(space.consistent());
}

// What a thing is may change while it lies there, and nowhere is too far.
TEST(spatial, kinds_and_distances)
{
    SpatialIndex space{"test"};
    Thing thing(space, 0), far_away(space, 1);
    thing.spatial.type = STYPE_RENDERABLE;
    thing.spatial.sphere.set({0.f, 0.f, 0.f}, 1.f);
    thing.spatial_register();
    far_away.spatial.type = STYPE_COLLIDEABLE;
    far_away.spatial.sphere.set({250000.f, 90000.f, -250000.f}, 2.f);
    far_away.spatial_register();

    Found found;
    const auto of = [&](u32 mask) { return space.q_sphere(found, mask, {0.f, 0.f, 0.f}, 1.f), found.size(); };
    CHECK(of(STYPE_VISIBLEFORAI) == 0);
    thing.spatial.type |= STYPE_VISIBLEFORAI;
    CHECK(of(STYPE_VISIBLEFORAI) == 1);
    thing.spatial.type &= ~STYPE_RENDERABLE;
    CHECK(of(STYPE_RENDERABLE) == 0);
    thing.spatial.type = 0;
    CHECK(of(~0u) == 1, "every thing, one without a kind as well");

    space.q_box(found, STYPE_COLLIDEABLE, {250000.f, 90000.f, -250000.f}, {1.f, 1.f, 1.f});
    CHECK(found.size() == 1);
    const Fvector start{249000.f, 90000.f, -250000.f}, dir{1.f, 0.f, 0.f};
    space.q_ray(found, STYPE_COLLIDEABLE, start, dir, 1000.f);
    CHECK(found.size() == 1);
    space.q_ray(found, STYPE_COLLIDEABLE, start, dir, 900.f);
    CHECK(found.empty());
    space.q_ray(found, STYPE_COLLIDEABLE | STYPE_SHAPE, start, dir, 1000.f);
    CHECK(found.empty(), "a ray asks for all of the bits");
}

// Readers never see a walker gone or in two places, whatever the writers do meanwhile.
TEST(spatial, threads_ask_while_things_move)
{
    Scene scene(1000);
    Thing walker(scene.space, 5000);
    walker.spatial.type = STYPE_REACTTOSOUND | STYPE_OBSTACLE | STYPE_SHAPE;
    walker.spatial.sphere.set({0.f, 0.f, 0.f}, 0.5f);
    walker.spatial_register();

    std::atomic<bool> stop{};
    std::atomic<u32> missed{}, asked{};
    std::vector<std::thread> readers;
    for (u32 reader = 0; reader < 4; ++reader)
        readers.emplace_back([&] {
            Found seen;
            while (!stop.load(std::memory_order_relaxed))
            {
                scene.space.q_box(seen, STYPE_REACTTOSOUND, {0.f, 0.f, 0.f}, {450.f, 150.f, 450.f});
                missed += std::count(seen.begin(), seen.end(), static_cast<const ISpatial*>(&walker)) != 1;
                ++asked;
            }
        });
    while (asked < 100)
        std::this_thread::yield();
    for (u32 frame = 0; frame < 300; ++frame)
    {
        for (u32 step = 0; step < 20; ++step)
        {
            walker.spatial.sphere.P = scene.place();
            walker.spatial_move();
        }
        scene.live();
    }
    stop = true;
    for (std::thread& reader : readers)
        reader.join();
    CHECK(missed == 0, "%u of %u", missed.load(), asked.load());
    CHECK(scene.space.consistent());
}

TEST(spatial_bench, queries)
{
    for (const u32 count : {1000u, 3000u, 10000u})
    {
        Scene scene(count);
        std::vector<Query> queries;
        for (u32 i = 0; i < 2000; ++i)
            queries.push_back(scene.query());
        for (u32 frame = 0; frame < 30; ++frame)
            scene.live();
        const auto time = [&](const char* name, auto&& ask) {
            double best = 1e9;
            size_t found = 0;
            for (u32 pass = 0; pass < 7; ++pass)
            {
                found = 0;
                const tests::Stopwatch watch;
                for (const Query& q : queries)
                    found += ask(q).size();
                best = std::min(best, watch.ms());
            }
            printf("    %5u things, %-8s %7.0f ns, %6.1f found\n", count, name, best * 1e6 / queries.size(), double(found) / queries.size());
        };
        time("box", [&](const Query& q) -> const Found& { return scene.box(q); });
        time("sphere", [&](const Query& q) -> const Found& { return scene.sphere(q); });
        time("ray", [&](const Query& q) -> const Found& { return scene.ray(q); });
        time("frustum", [&](const Query& q) -> const Found& { return scene.frustum(q); });

        const auto upkeep = [&](const char* name, auto&& frame) {
            double best = 1e9;
            const u32 before = scene.space.counts().layouts;
            for (u32 pass = 0; pass < 7; ++pass)
            {
                const tests::Stopwatch watch;
                for (u32 i = 0; i < 20; ++i)
                    frame();
                best = std::min(best, watch.ms());
            }
            printf("    %5u things, %s %7.0f ns, %.2f layouts\n", count, name, best * 1e6 / 20, (scene.space.counts().layouts - before) / 140.);
        };
        upkeep("a frame of walking", [&] { scene.walk(), scene.space.update(); });
        upkeep("a frame of life   ", [&] { scene.live(); });
    }
}
