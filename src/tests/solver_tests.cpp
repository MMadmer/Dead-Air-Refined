// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The solver of rigid bodies (src/xrPhysics/Solver, docs/dead-air/ENGINE_ARCHITECTURE.md, section 5), without the game's
// objects: bodies over a ground of triangles.

#include "physics_stage.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "xrCDB/xrCDB.h"
#include "xrPhysics/Solver/SolverWorld.h"

#include <array>
#include <bit>
#include <functional>

using namespace physics_stage;
using Solver::BodyDesc;
using Solver::BodyId;
using Solver::Mass;
using Solver::Motion;
using Solver::Part;

namespace
{
Part box_part(const Fvector& half, u16 material, const Fvector& center = {})
{
    Fobb box;
    box.m_rotate.identity();
    box.m_translate = center;
    box.m_halfsize = half;
    return {box, material};
}

Part ball_part(float radius, u16 material)
{
    Fsphere ball;
    ball.P = {};
    ball.R = radius;
    return {ball, material};
}

Part drum_part(float radius, float height, u16 material)
{
    Fcylinder drum;
    drum.m_center = {};
    drum.m_direction = vec(0.f, 1.f, 0.f);
    drum.m_height = height;
    drum.m_radius = radius;
    return {drum, material};
}

Fmatrix place_at(const Fvector& position)
{
    Fmatrix place = Fidentity;
    place.c = position;
    return place;
}

// A ground and the solver over it.
struct Arena
{
    CDB::MODEL level;
    std::unique_ptr<Solver::World> world;

    explicit Arena(const Ground& ground)
    {
        load_materials();
        level.build(ground.verts.data(), u32(ground.verts.size()), ground.tris.data(), u32(ground.tris.size()));
        world = std::make_unique<Solver::World>(level);
    }

    BodyId add(const Part& part, float mass, const Fvector& at, const std::function<void(BodyDesc&)>& change = {}) const
    {
        BodyDesc desc;
        desc.parts = {&part, 1};
        desc.mass = Mass::of(part, mass);
        desc.place = place_at(at);
        if (change)
            change(desc);
        return world->add(desc);
    }

    void run(float seconds, const std::function<void()>& after_step = {}) const
    {
        for (int step = 0, steps = iFloor(seconds / fixed_step + 0.5f); step < steps; ++step)
        {
            world->step();
            if (after_step)
                after_step();
        }
    }
    Fvector at(BodyId id) const { return world->place(id).c; }
};

Ground wide_floor(u16 material = mConcrete)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, 0.f), 20.f, material);
    return ground;
}

// The way a body moves along a line under a steady pull, by the rule of the air.
struct Line
{
    float speed{}, way{};
    void step(float pull, float mass)
    {
        speed = std::max(0.f, speed + (pull - default_k_l * speed * speed / mass) * fixed_step);
        way += speed * fixed_step;
        speed /= default_l_scale;
    }
};
} // namespace

TEST(solver, mass_of_forms)
{
    const Mass box = Mass::of(box_part(vec(0.5f, 1.f, 0.25f), mWoodBox), 12.f);
    CHECK_NEAR(box.inertia.m[0][0], 12.f / 3.f * (1.f + 0.0625f), 1e-3f);
    CHECK_NEAR(box.inertia.m[1][1], 12.f / 3.f * (0.25f + 0.0625f), 1e-3f);
    CHECK_NEAR(box.inertia.m[2][2], 12.f / 3.f * (0.25f + 1.f), 1e-3f);

    // The same box in two unequal pieces.
    const std::array pieces{box_part(vec(0.5f, 0.25f, 0.25f), mWoodBox, vec(3.f, -0.75f, 1.f)),
        box_part(vec(0.5f, 0.75f, 0.25f), mWoodBox, vec(3.f, 0.25f, 1.f))};
    const Mass glued = Mass::of(pieces, 12.f);
    CHECK_NEAR(glued.amount, 12.f, 1e-4f);
    CHECK_NEAR(glued.center.distance_to(vec(3.f, 0.f, 1.f)), 0.f, 1e-4f);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            CHECK_NEAR(glued.inertia.m[row][column], box.inertia.m[row][column], 1e-3f, "%d %d", row, column);

    const Mass drum = Mass::of(drum_part(0.3f, 0.8f, mBarrel), 40.f);
    CHECK_NEAR(drum.inertia.m[1][1], 0.5f * 40.f * 0.09f, 1e-3f);
    CHECK_NEAR(drum.inertia.m[0][0], 40.f / 12.f * (3.f * 0.09f + 0.64f), 1e-3f);
    CHECK_NEAR(drum.inertia.m[2][2], drum.inertia.m[0][0], 1e-4f);
}

TEST(solver, classes_say_who_meets)
{
    constexpr CLClassBits limb = cbClassDynamic | cbNCGroupObject;
    static_assert(!classes_collide(limb, 7, limb, 7));
    static_assert(classes_collide(limb, 7, limb, 8));
    static_assert(classes_collide(limb, 7, cbClassDynamic, 7));
    // One side is enough to pass through the other.
    static_assert(!classes_collide(cbClassCharacter | cbNCClassSmall, 0, cbClassSmall | cbClassDynamic, 0));
    static_assert(!classes_collide(cbClassSmall | cbClassDynamic, 0, cbClassCharacter | cbNCClassSmall, 0));
    static_assert(classes_collide(cbClassSmall | cbNCClassSmall, 0, cbClassDynamic, 0));
    static_assert(!classes_collide_level(cbClassDynamic | cbNCStatic));

    const Arena arena(wide_floor());
    const auto of = [](CLClassBits classes, CGID group) {
        return [=](BodyDesc& desc) {
            desc.classes = classes;
            desc.group = group;
        };
    };
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    arena.add(crate, 20.f, vec(0.f, 0.25f, 0.f), of(limb, 7));
    const BodyId friendly = arena.add(crate, 20.f, vec(0.f, 1.5f, 0.f), of(limb, 7));
    arena.add(crate, 20.f, vec(5.f, 0.25f, 0.f), of(limb, 7));
    const BodyId stranger = arena.add(crate, 20.f, vec(5.f, 1.5f, 0.f), of(limb, 8));
    const BodyId ghost = arena.add(crate, 20.f, vec(10.f, 1.5f, 0.f), of(cbClassDynamic | cbNCStatic, 0));
    arena.run(2.f);
    CHECK_NEAR(arena.at(friendly).y, 0.25f, 0.01f);
    CHECK_NEAR(arena.at(stranger).y, 0.75f, 0.02f);
    CHECK(arena.at(ghost).y < -5.f);
}

TEST(solver, falls_by_gravity_and_air)
{
    const Arena arena(wide_floor());
    const BodyId light = arena.add(box_part(vec(0.2f, 0.2f, 0.2f), mWoodBox), 0.05f, vec(0.f, 40.f, 0.f));
    const BodyId heavy = arena.add(ball_part(0.2f, mWoodBox), 50.f, vec(5.f, 40.f, 0.f));
    const BodyId hung = arena.add(ball_part(0.2f, mWoodBox), 50.f, vec(10.f, 40.f, 0.f), [](BodyDesc& desc) { desc.falls = false; });
    Line light_line, heavy_line;
    arena.run(1.f, [&] {
        light_line.step(default_world_gravity, 0.05f);
        heavy_line.step(default_world_gravity, 50.f);
    });
    CHECK_NEAR(40.f - arena.at(light).y, light_line.way, 0.01f);
    CHECK_NEAR(40.f - arena.at(heavy).y, heavy_line.way, 0.01f);
    CHECK_NEAR(-arena.world->velocity(heavy).y, heavy_line.speed, 0.01f);
    CHECK_NEAR(arena.at(hung).y, 40.f, 1e-4f);
}

TEST(solver, every_form_comes_to_rest_and_sleeps)
{
    const Arena arena(wide_floor());
    const BodyId crate = arena.add(box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox), 20.f, vec(0.f, 1.f, 0.f));
    const BodyId drum = arena.add(drum_part(0.28f, 0.9f, mBarrel), 40.f, vec(3.f, 1.f, 0.f));
    const BodyId ball = arena.add(ball_part(0.1f, mWoodBox), 5.f, vec(6.f, 1.f, 0.f));
    // A small flat thing, and one of two materials whose center of mass is aside of its frame.
    const BodyId tin = arena.add(box_part(vec(0.04f, 0.01f, 0.03f), mIronBall), 0.2f, vec(0.f, 0.5f, 3.f));
    const std::array halves{box_part(vec(0.2f, 0.1f, 0.2f), mWoodBox, vec(0.f, 0.1f, 0.f)),
        box_part(vec(0.05f, 0.05f, 0.05f), mBarrel, vec(0.f, 0.25f, 0.f))};
    const BodyId uneven = arena.add(halves[0], 10.f, vec(3.f, 0.5f, 3.f), [&](BodyDesc& desc) {
        desc.parts = halves;
        desc.mass = Mass::of(halves, 10.f);
    });
    arena.run(5.f);
    CHECK_NEAR(arena.at(crate).y, 0.25f, 0.006f);
    CHECK_NEAR(arena.at(drum).y, 0.45f, 0.006f);
    CHECK_NEAR(arena.at(ball).y, 0.1f, 0.006f);
    CHECK_NEAR(arena.at(tin).y, 0.01f, 0.006f);
    CHECK_NEAR(arena.at(uneven).y, 0.f, 0.006f);
    CHECK_NEAR(arena.at(crate).x, 0.f, 0.01f);
    CHECK(arena.world->awake_count() == 0);
}

TEST(solver, friction_is_the_product_of_two)
{
    const Arena arena(wide_floor());
    for (const auto& [material, friction] : {std::pair{mWoodBox, 1.f}, std::pair{mCarBody, 0.3f}})
    {
        const BodyId plank = arena.add(box_part(vec(0.5f, 0.1f, 0.5f), material), 30.f, vec(-10.f, 0.1f, 0.f));
        arena.world->set_velocity(plank, vec(6.f, 0.f, 0.f), {});
        Line line{6.f};
        arena.run(4.f, [&, friction = friction] { line.step(-friction * default_world_gravity, 30.f); });
        CHECK_NEAR(arena.at(plank).x + 10.f, line.way, 0.05f + line.way * 0.1f, "friction %g", friction);
        arena.world->remove(plank);
    }
}

TEST(solver, bounces_only_from_the_speed_of_the_material)
{
    const Arena arena(wide_floor(mBricks));
    for (const float height : {2.f, 0.3f})
    {
        const BodyId ball = arena.add(ball_part(0.1f, mBricks), 2.f, vec(0.f, 0.1f + height, 0.f));
        float down = 0.f, up = 0.f;
        arena.run(1.5f, [&] {
            const float speed = arena.world->velocity(ball).y;
            down = std::max(down, -speed);
            up = std::max(up, speed);
        });
        CHECK((down > 5.f) == (height > 1.f)); // m/s, the start of the material
        CHECK_NEAR(up, height > 1.f ? 0.3f * down : 0.f, 0.05f * down, "from %g m", height);
        arena.world->remove(ball);
    }
}

TEST(solver, slopes_hold_and_let_go)
{
    Ground ground;
    ground.slope(vec(0.f, 0.f, 0.f), 5.f, 20.f, 30.f, mConcrete); // its tangent is 0.58
    const Arena arena(ground);
    const auto add = [&](u16 material, float x) {
        const Fvector at = vec(x, 10.f * tanf(deg2rad(30.f)) + 0.13f, 10.f);
        return arena.add(box_part(vec(0.4f, 0.1f, 0.4f), material), 30.f, at,
            [&at](BodyDesc& desc) { desc.place.setHPB(0.f, deg2rad(30.f), 0.f).c = at; });
    };
    const BodyId rough = add(mWoodBox, -2.f), smooth = add(mCarBody, 2.f);
    arena.run(3.f);
    CHECK_NEAR(arena.at(rough).z, 10.f, 0.1f);
    CHECK(!arena.world->awake(rough));
    CHECK(arena.at(smooth).z < 8.f);
}

TEST(solver, stack_stands)
{
    const Arena arena(wide_floor());
    std::array<BodyId, 6> stack;
    for (size_t i = 0; i < stack.size(); ++i)
        stack[i] = arena.add(box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox), 20.f, vec(0.f, 0.25f + 0.5f * float(i), 0.f));
    arena.run(6.f);
    for (size_t i = 0; i < stack.size(); ++i)
        CHECK_NEAR(arena.at(stack[i]).distance_to(vec(0.f, 0.25f + 0.5f * float(i), 0.f)), 0.f, 0.04f, "box %zu", i);
    CHECK(arena.world->awake_count() == 0);
}

TEST(solver, fast_body_stops_at_what_is_solid)
{
    Ground ground = wide_floor();
    ground.box(vec(10.f, 0.f, -2.f), vec(10.1f, 4.f, 2.f), mConcrete);
    ground.box(vec(5.f, 0.f, 4.f), vec(5.1f, 4.f, 8.f), mBush);
    const Arena arena(ground);
    const BodyId stopped = arena.add(ball_part(0.05f, mIronBall), 1.f, vec(0.f, 2.f, 0.f));
    const BodyId passed = arena.add(ball_part(0.05f, mIronBall), 1.f, vec(0.f, 2.f, 6.f));
    for (const BodyId ball : {stopped, passed})
        arena.world->set_velocity(ball, vec(140.f, 0.f, 0.f), {});
    float farthest = 0.f;
    arena.run(0.3f, [&] { farthest = std::max(farthest, arena.at(stopped).x); });
    CHECK(farthest > 9.8f && farthest < 10.f);
    CHECK(arena.at(passed).x > 15.f);
}

TEST(solver, ground_that_slows_down)
{
    load_materials();
    // A bush of the stage that holds as water does.
    SGameMtl& bush = *GMLib.GetMaterialByIdx(mBush);
    const float flotation = bush.fFlotationFactor;
    bush.fFlotationFactor = 0.8f;
    bush.Flags.set(SGameMtl::flSlowDown, true);
    {
        Ground ground = wide_floor();
        ground.quad(vec(-2.f, 1.f, -2.f), vec(-2.f, 1.f, 2.f), vec(2.f, 1.f, 2.f), vec(2.f, 1.f, -2.f), mBush);
        const Arena arena(ground);
        const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
        const BodyId held = arena.add(crate, 20.f, vec(0.f, 3.f, 0.f));
        const BodyId falling = arena.add(crate, 20.f, vec(5.f, 3.f, 0.f));
        // A thing that flies like a ray is stopped by a liquid alone.
        const BodyId ray = arena.add(crate, 20.f, vec(1.5f, 3.f, 0.f), [](BodyDesc& desc) { desc.ray_motion = true; });
        float held_speed = 0.f, falling_speed = 0.f;
        arena.run(3.f, [&] {
            // Half way into the face: from there on the box is under it.
            const auto half_way = [&](BodyId body) { return arena.at(body).y > 1.f && arena.at(body).y < 1.1f; };
            if (half_way(held))
                held_speed = std::max(held_speed, -arena.world->velocity(held).y);
            if (half_way(falling))
                falling_speed = std::max(falling_speed, -arena.world->velocity(falling).y);
            if (arena.at(ray).y > 0.4f)
                CHECK_NEAR(arena.at(ray).y, arena.at(falling).y, 0.01f);
        });
        CHECK(held_speed > 0.f && held_speed < 0.5f * falling_speed);
        CHECK_NEAR(arena.at(held).y, 0.25f, 0.01f);
    }
    bush.fFlotationFactor = flotation;
    bush.Flags.set(SGameMtl::flSlowDown, false);

    // Solid ground of its own flotation stops a slide sooner than friction would.
    const Arena arena(wide_floor(mEarthSlide));
    const BodyId plank = arena.add(box_part(vec(0.5f, 0.1f, 0.5f), mWoodBox), 30.f, vec(-10.f, 0.1f, 0.f));
    arena.world->set_velocity(plank, vec(6.f, 0.f, 0.f), {});
    Line line{6.f};
    arena.run(3.f, [&] { line.step(-0.3f * default_world_gravity, 30.f); });
    CHECK(arena.at(plank).x + 10.f < 0.8f * line.way);
}

TEST(solver, wakes_when_something_happens)
{
    const Arena arena(wide_floor());
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    const BodyId lower = arena.add(crate, 20.f, vec(0.f, 0.25f, 0.f));
    const BodyId upper = arena.add(crate, 20.f, vec(0.f, 0.75f, 0.f));
    const BodyId far_one = arena.add(crate, 20.f, vec(10.f, 0.25f, 0.f));
    const auto settle = [&] {
        arena.run(4.f);
        CHECK(arena.world->awake_count() == 0);
    };
    settle();

    arena.world->push(far_one, vec(40.f, 0.f, 0.f), arena.at(far_one));
    CHECK(arena.world->awake(far_one) && !arena.world->awake(lower));
    CHECK_NEAR(arena.world->velocity(far_one).x, 2.f, 1e-3f);
    arena.run(0.2f);
    CHECK(arena.at(far_one).x > 10.05f);
    settle();

    Fbox around;
    around.set(vec(-1.f, -1.f, -1.f), vec(1.f, 0.1f, 1.f));
    arena.world->level_changed(around);
    CHECK(arena.world->awake(lower) && !arena.world->awake(far_one));
    settle();

    // A body wakes what it knocks against.
    const BodyId brick = arena.add(box_part(vec(0.1f, 0.1f, 0.1f), mWoodBox), 10.f, vec(9.f, 0.1f, 0.f));
    arena.world->set_velocity(brick, vec(8.f, 0.f, 0.f), {});
    const float before = arena.at(far_one).x;
    arena.run(0.5f);
    CHECK(arena.at(far_one).x > before + 0.03f);
    settle();

    arena.world->remove(lower);
    settle();
    CHECK_NEAR(arena.at(upper).y, 0.25f, 0.006f);
}

TEST(solver, led_body_carries_and_stands)
{
    const Arena arena(wide_floor());
    const BodyId lift = arena.add(
        box_part(vec(1.f, 0.1f, 1.f), mWoodBox), 100.f, vec(0.f, 0.5f, 0.f), [](BodyDesc& desc) { desc.motion = Motion::led; });
    const BodyId load = arena.add(box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox), 200.f, vec(0.f, 0.85f, 0.f));
    arena.run(1.f);
    float height = 0.5f;
    for (int step = 0; step < 200; ++step)
    {
        height += 0.01f;
        arena.world->lead(lift, place_at(vec(0.f, height, 0.f)));
        arena.world->step();
    }
    CHECK_NEAR(arena.at(lift).y, 2.5f, 1e-3f);
    CHECK_NEAR(arena.at(load).y, 2.85f, 0.03f);
    // Nobody leads it any more.
    arena.run(4.f);
    CHECK_NEAR(arena.at(lift).y, 2.5f, 1e-3f);
    CHECK_NEAR(arena.at(load).y, 2.85f, 0.01f);
    CHECK(arena.world->awake_count() == 0);
}

TEST(solver, a_body_changes_what_it_is)
{
    const Arena arena(wide_floor());
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    const BodyId hung = arena.add(crate, 20.f, vec(0.f, 2.f, 0.f), [](BodyDesc& desc) { desc.motion = Motion::still; });
    arena.run(0.5f);
    CHECK_NEAR(arena.at(hung).y, 2.f, 1e-5f);
    arena.world->set_motion(hung, Motion::free);
    arena.run(4.f);
    CHECK_NEAR(arena.at(hung).y, 0.25f, 0.006f);
    CHECK(!arena.world->awake(hung));

    Solver::Air thick;
    thick.linear_limit = 1.f;
    arena.world->set_air(hung, thick);
    arena.world->set_place(hung, place_at(vec(0.f, 3.f, 0.f)));
    arena.run(1.f);
    CHECK_NEAR(arena.at(hung).y, 2.f, 0.1f);

    arena.world->set_classes(hung, cbClassDynamic | cbNCStatic, 0);
    arena.run(4.f);
    CHECK(arena.at(hung).y < -1.f);
}

TEST(solver, rules_say_who_passes)
{
    const Arena arena(wide_floor());
    // Somebody whose bodies are told apart; never looked into.
    const std::array<u8, 2> people{};
    const auto person = [&people](size_t i) { return reinterpret_cast<const IPhysicsShellHolder*>(&people[i]); };
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    // Two boxes fall one on the other; the height the upper one comes to rest at.
    const auto upper_rests = [&](float x, const SPHContactRules& lower_rules, const SPHContactRules& upper_rules) {
        const auto ruled = [](const SPHContactRules& rules) { return [&rules](BodyDesc& desc) { desc.rules = rules; }; };
        arena.add(crate, 20.f, vec(x, 0.25f, 0.f), ruled(lower_rules));
        const BodyId upper = arena.add(crate, 20.f, vec(x, 1.f, 0.f), ruled(upper_rules));
        arena.run(2.f);
        return arena.at(upper).y;
    };
    constexpr float passed = 0.25f, stopped = 0.75f;
    SPHContactRules part_of_one, own, thrown, door, somebody, guest;
    part_of_one.whole = &arena;
    own.owner = person(0);
    thrown.passes = person(0);
    somebody.owner = person(1);
    door.door = true;
    guest = somebody;
    guest.held_by_doors = true;
    CHECK_NEAR(upper_rests(-15.f, part_of_one, part_of_one), passed, 0.02f);
    CHECK_NEAR(upper_rests(-12.f, part_of_one, {}), stopped, 0.02f);
    CHECK_NEAR(upper_rests(-9.f, own, thrown), passed, 0.02f);
    CHECK_NEAR(upper_rests(-6.f, somebody, thrown), stopped, 0.02f);
    CHECK_NEAR(upper_rests(-3.f, door, somebody), passed, 0.02f);
    CHECK_NEAR(upper_rests(0.f, door, guest), stopped, 0.02f);
    CHECK_NEAR(upper_rests(3.f, door, {}), stopped, 0.02f);

    // What does not push others is stopped by them all the same.
    SPHContactRules gentle;
    gentle.others_stand = true;
    const BodyId light = arena.add(crate, 1.f, vec(10.f, 0.25f, 0.f));
    const BodyId heavy = arena.add(crate, 500.f, vec(8.f, 0.25f, 0.f), [&](BodyDesc& desc) { desc.rules = gentle; });
    arena.world->set_velocity(heavy, vec(8.f, 0.f, 0.f), {});
    arena.run(2.f);
    CHECK_NEAR(arena.at(light).x, 10.f, 0.01f);
    CHECK(arena.at(heavy).x < 9.52f);

    // The thrown one is held by its owner once it has nobody to pass.
    const BodyId owner = arena.add(crate, 20.f, vec(14.f, 0.25f, 0.f), [&](BodyDesc& desc) { desc.rules = own; });
    const BodyId grenade = arena.add(ball_part(0.05f, mIronBall), 0.5f, vec(14.f, 0.3f, 0.f), [&](BodyDesc& desc) {
        desc.rules = thrown;
        desc.falls = false;
    });
    arena.run(0.5f);
    CHECK_NEAR(arena.at(grenade).y, 0.3f, 1e-3f);
    arena.world->set_place(grenade, place_at(vec(14.f, 1.f, 0.f)));
    arena.world->set_rules(grenade, {});
    arena.world->set_velocity(grenade, vec(0.f, -2.f, 0.f), {});
    arena.run(1.f);
    CHECK(arena.at(grenade).y > arena.at(owner).y + 0.25f);
}

TEST(solver, tells_what_met)
{
    load_materials();
    Ground ground = wide_floor();
    ground.quad(vec(4.f, 1.f, -2.f), vec(4.f, 1.f, 2.f), vec(8.f, 1.f, 2.f), vec(8.f, 1.f, -2.f), mBush);
    ground.box(vec(12.f, 0.f, -2.f), vec(12.1f, 4.f, 2.f), mConcrete);
    const Arena arena(ground);
    const auto heard = [](BodyDesc& desc) { desc.rules.heard = true; };
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    Part limb = crate;
    limb.bone = 5;

    // A landing: told in the step it happens in, with the motion it began with.
    arena.add(crate, 20.f, vec(-5.f, 2.f, 0.f)); // nobody hears of it
    const BodyId faller = arena.add(limb, 20.f, vec(0.f, 2.f, 0.f), heard);
    float speed = 0.f;
    while (arena.world->touches().empty() && arena.at(faller).y > 0.f)
    {
        speed = -arena.world->velocity(faller).y;
        arena.world->step();
    }
    CHECK(speed > 6.f);
    CHECK(!arena.world->touches().empty());
    for (const Solver::Touch& touch : arena.world->touches())
    {
        CHECK(touch.first.body == faller && touch.second.body == BodyId::none && touch.held);
        CHECK(touch.first.bone == 5 && touch.first.material == mWoodBox && touch.second.material == mConcrete);
        CHECK(touch.triangle < ground.tris.size() && ground.tris[touch.triangle].material == mConcrete);
        CHECK_NEAR(touch.normal.y, 1.f, 1e-3f);
        CHECK_NEAR(touch.point.y, 0.f, 0.03f);
        CHECK_NEAR(touch.energy, 10.f * speed * speed, 1.f);
        CHECK_NEAR(touch.first.energy, touch.energy, 1e-2f);
        CHECK_NEAR(touch.first.impact, speed * sqrtf(20.f), 0.05f);
        CHECK(touch.second.energy == 0.f);
    }
    arena.run(3.f);
    CHECK(arena.world->awake_count() == 0);
    arena.world->step();
    CHECK(arena.world->touches().empty());

    // A blow: the energy lost is that of the two together, and each side is told with what it brought.
    const BodyId target = arena.add(crate, 30.f, vec(-10.f, 0.25f, 3.f), heard);
    const BodyId hammer = arena.add(crate, 10.f, vec(-12.f, 1.f, 3.f), [](BodyDesc& desc) { desc.falls = false; });
    arena.run(1.f);
    arena.world->set_place(hammer, place_at(vec(-10.f, 0.85f, 3.f)));
    arena.world->set_velocity(hammer, vec(0.f, -6.f, 0.f), {});
    float lost = 0.f, brought = 0.f, calm = 0.f;
    arena.run(0.2f, [&] {
        for (const Solver::Touch& touch : arena.world->touches())
        {
            if (touch.second.body == BodyId::none)
                continue;
            const bool first = touch.first.body == hammer;
            CHECK(first || touch.second.body == hammer);
            lost = std::max(lost, touch.energy);
            brought = std::max(brought, first ? touch.first.energy : touch.second.energy);
            calm = std::max(calm, first ? touch.second.energy : touch.first.energy);
        }
    });
    CHECK_NEAR(lost, 0.5f * 7.5f * 36.f, 8.f);
    CHECK_NEAR(brought, 0.5f * 10.f * 36.f, 8.f);
    CHECK(calm < 1.f);
    CHECK(arena.at(target).y > 0.2f);

    // What passes through is told as well, and a ghost holds nothing.
    const BodyId diver = arena.add(crate, 20.f, vec(6.f, 2.f, 0.f), heard);
    const BodyId ghost = arena.add(
        crate, 20.f, vec(0.f, 2.f, 10.f), [](BodyDesc& desc) { desc.rules.ghost = desc.rules.heard = true; });
    bool bush = false, floor = false;
    arena.run(1.5f, [&] {
        for (const Solver::Touch& touch : arena.world->touches())
        {
            const bool through_bush = touch.first.body == diver && touch.second.material == mBush;
            const bool through_floor = touch.first.body == ghost;
            CHECK(touch.held == !(through_bush || through_floor));
            bush = bush || through_bush;
            floor = floor || through_floor;
        }
    });
    CHECK(bush && floor);
    CHECK_NEAR(arena.at(diver).y, 0.25f, 0.01f);
    CHECK(arena.at(ghost).y < -1.f);

    // A shot is told of at the wall it would have been behind, once.
    const BodyId bullet = arena.add(ball_part(0.05f, mIronBall), 1.f, vec(11.f, 2.f, 0.f), [](BodyDesc& desc) {
        desc.rules.ghost = desc.rules.heard = true;
        desc.falls = false;
    });
    arena.world->set_velocity(bullet, vec(140.f, 0.f, 0.f), {});
    int hits = 0;
    arena.run(0.05f, [&] {
        for (const Solver::Touch& touch : arena.world->touches())
        {
            if (touch.first.body != bullet || touch.normal.x > 0.f)
                continue;
            ++hits;
            CHECK_NEAR(touch.point.x, 12.f, 0.05f);
            CHECK(touch.first.middle.x < 12.f);
            CHECK_NEAR(touch.first.energy, 9800.f, 200.f);
        }
    });
    CHECK(hits == 1);
}

TEST(solver, an_obstacle_for_the_actor_holds_what_is_told_so)
{
    load_materials();
    SGameMtl& bush = *GMLib.GetMaterialByIdx(mBush);
    bush.Flags.set(SGameMtl::flActorObstacle, true);
    {
        Ground ground = wide_floor();
        ground.quad(vec(-4.f, 1.f, -4.f), vec(-4.f, 1.f, 4.f), vec(4.f, 1.f, 4.f), vec(4.f, 1.f, -4.f), mBush);
        const Arena arena(ground);
        const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
        const BodyId car = arena.add(
            crate, 20.f, vec(-2.f, 1.5f, 0.f), [](BodyDesc& desc) { desc.rules.actor_obstacles = true; });
        const BodyId box = arena.add(crate, 20.f, vec(2.f, 1.5f, 0.f));
        arena.run(2.f);
        CHECK_NEAR(arena.at(car).y, 1.25f, 0.01f);
        CHECK_NEAR(arena.at(box).y, 0.25f, 0.01f);
    }
    bush.Flags.set(SGameMtl::flActorObstacle, false);
}

TEST(solver, same_bits_on_any_number_of_threads)
{
    // A heap of everything, as numbers of its places and velocities.
    const auto heap = [] {
        Ground ground = wide_floor();
        ground.slope(vec(0.f, 0.f, 3.f), 6.f, 8.f, 35.f, mEarthSlide);
        ground.stairs(vec(0.f, 0.f, -6.f), 4.f, 0.2f, 0.3f, 10, mBricks);
        const Arena arena(ground);
        tests::Random random;
        std::array<BodyId, 150> bodies;
        for (size_t i = 0; i < bodies.size(); ++i)
        {
            const float size = random(0.08f, 0.35f);
            const Part part = i % 3 == 0 ? box_part(vec(size, random(0.05f, 0.4f), size), mWoodBox) :
                i % 3 == 1               ? ball_part(size, mBricks) :
                                           drum_part(size, random(0.1f, 0.9f), mBarrel);
            const Fvector at = vec(random(-2.f, 2.f), 0.5f + 0.06f * float(i), random(-2.f, 2.f));
            bodies[i] = arena.add(part, random(1.f, 60.f), at,
                [&](BodyDesc& desc) {
                    desc.place.setHPB(random(0.f, PI), random(0.f, PI), 0.f).c = at;
                    desc.rules.heard = i % 2;
                });
        }
        u64 bits = 0xcbf29ce484222325ull;
        const auto take = [&bits](const Fvector& v) {
            for (const float number : {v.x, v.y, v.z})
                bits = (bits ^ std::bit_cast<u32>(number)) * 0x100000001b3ull;
        };
        arena.run(3.f, [&] {
            for (const Solver::Touch& touch : arena.world->touches())
            {
                take(touch.point);
                take(vec(touch.depth, touch.energy, float(touch.triangle)));
            }
        });
        for (const BodyId body : bodies)
        {
            const Fmatrix place = arena.world->place(body);
            for (const Fvector& v : {place.i, place.j, place.c, arena.world->velocity(body), arena.world->turning(body)})
                take(v);
        }
        return bits;
    };
    const u64 with_jobs = heap();
    CHECK(heap() == with_jobs);
    xr_unique_ptr<TaskManager> scheduler = std::move(TaskScheduler);
    const u64 alone = heap();
    TaskScheduler = std::move(scheduler);
    CHECK(alone == with_jobs);
}
