// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The solver of rigid bodies (src/xrPhysics/Solver, docs/dead-air/ENGINE_ARCHITECTURE.md, section 5), without the game's
// objects: bodies over a ground of triangles.

#include "physics_stage.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "xrCDB/xrCDB.h"
#include "xrPhysics/Solver/SolverVehicle.h"
#include "xrPhysics/Solver/SolverWorld.h"
#include "xrPhysics/matrix_utils.h"

#include <algorithm>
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
        speed = std::max(0.f, speed + (pull - g_free_bodies->air * speed * speed / mass) * fixed_step);
        way += speed * fixed_step;
        speed /= g_free_bodies->slowed;
    }
};

// A ton on four wheels that hang under its corners, the front ones first; every other wheel is on the right.
struct Cart
{
    static constexpr float radius = 0.35f, mass = 1000.f, wheel_mass = 20.f, stiffness = 60000.f, base = 2.8f;
    static float stands() { return radius + 0.3f - mass * g_free_bodies->gravity / (4.f * stiffness); }

    const Arena& arena;
    BodyId body;
    std::array<BodyId, 4> wheels;
    std::unique_ptr<Solver::Vehicle> vehicle;

    // `tracks`: the wheels of a side turn together.
    Cart(const Arena& over, const Fmatrix& place, bool tracks = false) : arena(over)
    {
        SPHContactRules rules;
        rules.whole = this;
        body = arena.add(box_part(vec(0.8f, 0.3f, 2.f), mCarBody), mass, {}, [&](BodyDesc& desc) {
            desc.place = place;
            desc.rules = rules;
            desc.air.linear_scale = desc.air.angular_scale = 1.f; // as a car of the game is
        });
        rules.ghost = true;
        std::array<Solver::WheelDesc, 4> descs;
        for (u32 i = 0; i < descs.size(); ++i)
        {
            const Fvector hub = vec(i % 2 ? 0.8f : -0.8f, -0.3f, i < 2 ? 0.5f * base : -0.5f * base);
            Fcylinder form;
            form.m_center = {};
            form.m_direction = vec(1.f, 0.f, 0.f);
            form.m_height = 0.2f;
            form.m_radius = radius;
            const Part tyre{form, mCarWheel};
            Fmatrix at;
            at.mul_43(place, place_at(hub));
            wheels[i] = arena.add(tyre, wheel_mass, {}, [&](BodyDesc& desc) {
                desc.place = at;
                desc.rules = rules;
                desc.motion = Motion::led;
            });
            Solver::WheelDesc& desc = descs[i];
            desc.body = wheels[i];
            desc.rest = place_at(hub);
            desc.hub = hub;
            desc.radius = radius;
            desc.width = 0.2f;
            desc.rise = 0.2f;
            desc.inertia = Mass::of(tyre, wheel_mass).inertia.i.x;
            desc.material = mCarWheel;
            desc.track = tracks ? u16(1 + i % 2) : u16(0);
            desc.spring = {stiffness, 5000.f};
        }
        vehicle = std::make_unique<Solver::Vehicle>(*arena.world, body, Solver::VehicleDesc{.wheels = descs});
    }

    void work(const Solver::WheelWork& front, const Solver::WheelWork& rear) const
    {
        for (u32 i = 0; i < 4; ++i)
            vehicle->work(i, i < 2 ? front : rear);
    }
    Fvector at() const { return arena.at(body); }
    float speed() const { return arena.world->velocity(body).dotproduct(arena.world->place(body).k); }
};

Ground wide_field(u16 material = mConcrete)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, 0.f), 100.f, material);
    return ground;
}
} // namespace

TEST(solver, mass_of_forms)
{
    const Mass box = Mass::of(box_part(vec(0.5f, 1.f, 0.25f), mWoodBox), 12.f);
    CHECK_NEAR(box.inertia.i.x, 12.f / 3.f * (1.f + 0.0625f), 1e-3f);
    CHECK_NEAR(box.inertia.j.y, 12.f / 3.f * (0.25f + 0.0625f), 1e-3f);
    CHECK_NEAR(box.inertia.k.z, 12.f / 3.f * (0.25f + 1.f), 1e-3f);

    // The same box in two unequal pieces.
    const std::array pieces{box_part(vec(0.5f, 0.25f, 0.25f), mWoodBox, vec(3.f, -0.75f, 1.f)),
        box_part(vec(0.5f, 0.75f, 0.25f), mWoodBox, vec(3.f, 0.25f, 1.f))};
    const Mass glued = Mass::of(pieces, 12.f);
    CHECK_NEAR(glued.amount, 12.f, 1e-4f);
    CHECK_NEAR(glued.center.distance_to(vec(3.f, 0.f, 1.f)), 0.f, 1e-4f);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            CHECK_NEAR(glued.inertia[row][column], box.inertia[row][column], 1e-3f, "%d %d", row, column);

    Mass left = glued;
    left.take(Mass::of(pieces[0], 3.f));
    const Mass upper = Mass::of(pieces[1], 9.f);
    CHECK_NEAR(left.amount, 9.f, 1e-4f);
    CHECK_NEAR(left.center.distance_to(upper.center), 0.f, 1e-3f);
    for (int axis = 0; axis < 3; ++axis)
        CHECK_NEAR(left.inertia[axis][axis], upper.inertia[axis][axis], 1e-2f, "%d", axis);

    const Mass drum = Mass::of(drum_part(0.3f, 0.8f, mBarrel), 40.f);
    CHECK_NEAR(drum.inertia.j.y, 0.5f * 40.f * 0.09f, 1e-3f);
    CHECK_NEAR(drum.inertia.i.x, 40.f / 12.f * (3.f * 0.09f + 0.64f), 1e-3f);
    CHECK_NEAR(drum.inertia.k.z, drum.inertia.i.x, 1e-4f);

    // About a center that is named: farther from it along x and y, no farther along z.
    const Mass eccentric = glued.about(vec(2.f, 0.5f, 1.f));
    CHECK_NEAR(eccentric.inertia.i.x, box.inertia.i.x + 12.f * 0.25f, 1e-2f);
    CHECK_NEAR(eccentric.inertia.k.z, box.inertia.k.z + 12.f * 1.25f, 1e-2f);
    CHECK_NEAR(eccentric.inertia.i.y, 12.f * 0.5f, 1e-2f);
    const Fvector spun = vec(1.f, -2.f, 3.f);
    CHECK_NEAR(eccentric.turned_by(eccentric.torque_for(spun)).distance_to(spun), 0.f, 1e-3f);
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
        light_line.step(g_free_bodies->gravity, 0.05f);
        heavy_line.step(g_free_bodies->gravity, 50.f);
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
        arena.run(4.f, [&, friction = friction] { line.step(-friction * g_free_bodies->gravity, 30.f); });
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
        const BodyId ray =
            arena.add(crate, 20.f, vec(1.5f, 3.f, 0.f), [](BodyDesc& desc) { desc.rules.thrown = true; });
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
    arena.run(3.f, [&] { line.step(-0.3f * g_free_bodies->gravity, 30.f); });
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

// Its weight is given to it with every step. Alone it is never let sleep; one that may sleep does so with what bears it.
TEST(solver, carried_body_sleeps_with_what_bears_it)
{
    const Arena arena(wide_floor());
    const BodyId crate = arena.add(box_part(vec(1.f, 0.25f, 1.f), mWoodBox), 30.f, vec(0.f, 0.25f, 0.f));
    const BodyId man = arena.add(box_part(vec(0.3f, 0.9f, 0.3f), mWoodBox), 100.f, vec(0.f, 1.4f, 0.f),
        [](BodyDesc& desc) { desc.falls = desc.turns = false; });
    const Fvector weight = vec(0.f, -g_free_bodies->gravity * fixed_step, 0.f);
    const auto stands = [&](bool may_sleep) {
        for (int step = 0; step < 500 && arena.world->awake(man); ++step)
        {
            arena.world->carry(man, arena.world->place(man), weight, weight, may_sleep);
            arena.world->step();
        }
    };
    stands(false);
    CHECK(arena.world->awake(man) && arena.world->awake(crate));
    stands(true);
    CHECK(!arena.world->awake(man) && !arena.world->awake(crate));
    CHECK_NEAR(arena.at(man).y, 1.4f, 0.02f);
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
    SPHContactRules part_of_one, own, thrown, door, somebody, guest, alone;
    part_of_one.whole = &arena;
    alone.alone = true;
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
    CHECK_NEAR(upper_rests(5.f, {}, alone), passed, 0.02f);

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

TEST(solver, says_how_far_a_way_is_free)
{
    Ground ground = wide_floor();
    ground.box(vec(2.5f, 0.f, -4.f), vec(3.5f, 2.f, 4.f), mConcrete);
    const Arena arena(ground);
    // Whose the body is; never looked into.
    const std::array<u8, 1> somebody{};
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    const BodyId body = arena.add(crate, 20.f, vec(0.f, 0.249f, 0.f),
        [&](BodyDesc& desc) { desc.rules.owner = reinterpret_cast<const IPhysicsShellHolder*>(&somebody); });

    // The floor it lies on does not hold it, the wall does: it slides on along that.
    const Fvector way = arena.world->free_way({&body, 1}, vec(5.f, 0.f, 1.f));
    CHECK_NEAR(way.x, 2.25f, 0.03f);
    CHECK_NEAR(way.y, 0.f, 0.03f);
    CHECK_NEAR(way.z, 1.f, 0.03f);
    CHECK_NEAR(arena.world->free_way({&body, 1}, vec(0.f, 0.f, -3.f)).z, -3.f, 0.01f);
    CHECK(arena.at(body).distance_to(vec(0.f, 0.249f, 0.f)) < 1e-4f);

    CHECK(arena.world->sunk(body) < 0.01f);
    arena.world->set_place(body, place_at(vec(0.f, 0.15f, 0.f)));
    CHECK_NEAR(arena.world->sunk(body), 0.1f, 0.01f);
    // A thing of its own owner does not count, another one does.
    arena.world->set_place(body, place_at(vec(0.f, 2.f, 0.f)));
    const BodyId near_it = arena.add(crate, 20.f, vec(0.f, 2.3f, 0.f));
    CHECK_NEAR(arena.world->sunk(body), 0.2f, 0.01f);
    arena.world->set_rules(near_it, arena.world->rules(body));
    CHECK_NEAR(arena.world->sunk(body), 0.f, 1e-4f);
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
        CHECK(touch.triangle < ground.tris.size() && ground.tris[touch.triangle].face.material == mConcrete);
        CHECK_NEAR(touch.normal.y, 1.f, 1e-3f);
        CHECK_NEAR(touch.point.y, 0.f, 0.03f);
        CHECK_NEAR(touch.energy, 10.f * speed * speed, 1.f);
        CHECK_NEAR(touch.first.energy, touch.energy, 1e-2f);
        CHECK_NEAR(touch.first.comes, speed, 0.011f);
        CHECK_NEAR(touch.first.impact, speed * sqrtf(20.f), 0.05f);
        CHECK(touch.second.energy == 0.f && touch.second.comes == 0.f);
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

    // The middle of one that turns stays, and its edge comes down all the same.
    const BodyId wheel = arena.add(box_part(vec(0.5f, 0.05f, 0.05f), mWoodBox), 10.f, vec(-14.f, 0.3f, -5.f),
        [](BodyDesc& desc) {
            desc.falls = false;
            desc.rules.heard = true;
        });
    arena.world->set_velocity(wheel, {}, vec(0.f, 0.f, 4.f));
    float comes = 0.f, falls = 0.f, impact = 0.f;
    for (int step = 0; step < 100 && comes <= 0.f; ++step)
    {
        arena.world->step();
        for (const Solver::Touch& touch : arena.world->touches())
            if (touch.first.body == wheel && touch.first.comes > comes)
            {
                comes = touch.first.comes;
                falls = touch.first.energy;
                impact = touch.first.impact;
            }
    }
    CHECK(comes > 1.f, "the edge came at %.2f m/s", comes);
    CHECK(falls < 1e-3f);
    CHECK_NEAR(impact, comes * sqrtf(10.f), 0.05f);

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

TEST(solver, says_who_woke_and_who_fell_asleep)
{
    const Arena arena(wide_floor());
    int whose = 0;
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    const BodyId lower = arena.add(crate, 20.f, vec(0.f, 0.25f, 0.f), [&](BodyDesc& desc) { desc.owner = &whose; });
    const BodyId upper = arena.add(crate, 20.f, vec(0.f, 0.75f, 0.f));
    CHECK(arena.world->owner(lower) == &whose && !arena.world->owner(upper));
    const auto told = [&](BodyId id) {
        const std::span<const BodyId> changed = arena.world->changed_rest();
        return std::ranges::find(changed, id) != changed.end();
    };
    int fell_asleep = 0;
    arena.run(3.f, [&] { fell_asleep += told(upper) && !arena.world->awake(upper); });
    CHECK(fell_asleep == 1);
    CHECK(arena.world->changed_rest().empty());

    // The one below goes, the one above is told of; the one that is gone is not.
    arena.world->remove(lower);
    arena.world->step();
    CHECK(told(upper) && !told(lower) && arena.world->awake(upper));
    arena.run(3.f);
    arena.world->wake(upper);
    arena.world->step();
    CHECK(told(upper) && arena.world->awake(upper));
    arena.world->put_to_rest(upper);
    CHECK(!arena.world->awake(upper));
    arena.world->step();
    CHECK(told(upper) && !arena.world->awake(upper));
}

TEST(solver, forces_act_for_a_step)
{
    const Arena arena(wide_floor());
    const BodyId crate = arena.add(box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox), 20.f, vec(0.f, 5.f, 0.f));
    arena.world->set_falls(crate, false);
    arena.world->add_force(crate, vec(20.f, 0.f, 0.f));
    arena.world->add_force(crate, vec(20.f, 0.f, 0.f), vec(0.f, 1.f, 0.f));
    CHECK_NEAR(arena.world->force(crate).x, 40.f, 1e-3f);
    CHECK_NEAR(arena.world->torque(crate).y, 1.f, 1e-3f);
    arena.world->set_force(crate, vec(200.f, 0.f, 0.f), {});
    arena.world->step();
    CHECK_NEAR(arena.world->velocity(crate).x, 200.f / 20.f * fixed_step / g_free_bodies->slowed, 1e-3f);
    CHECK(arena.world->turning(crate).y == 0.f);
    CHECK(_abs(arena.world->force(crate).x) < 0.1f); // the air alone
    CHECK(arena.world->load(crate).force.magnitude() < 0.1f); // what the caller did is not borne
}

TEST(solver, a_body_loses_a_part)
{
    const Arena arena(wide_floor());
    // A bar of two halves, held by its left end.
    const std::array<Part, 2> halves{box_part(vec(0.5f, 0.05f, 0.05f), mWoodBox, vec(0.5f, 0.f, 0.f)),
        box_part(vec(0.5f, 0.05f, 0.05f), mWoodBox, vec(1.5f, 0.f, 0.f))};
    const BodyId bar = arena.add(halves[0], 10.f, vec(0.f, 3.f, 0.f), [&](BodyDesc& desc) {
        desc.parts = halves;
        desc.mass = Mass::of(halves, 10.f);
        desc.falls = false;
    });
    CHECK_NEAR(arena.world->middle(bar).x, 1.f, 1e-4f);
    Solver::JointDesc desc;
    desc.second = bar;
    desc.at = vec(0.f, 3.f, 0.f);
    desc.axes.fill({Solver::JointLimits::none(), {}});
    const Solver::JointId held = arena.world->join(desc);
    arena.world->set_velocity(bar, vec(0.f, 0.f, -2.f), vec(0.f, 2.f, 0.f));
    CHECK_NEAR(arena.world->velocity_at(bar, vec(0.f, 3.f, 0.f)).magnitude(), 0.f, 1e-3f);

    arena.world->reshape(bar, {halves.data(), 1}, Mass::of(halves[0], 5.f));
    CHECK_NEAR(arena.at(bar).x, 0.f, 1e-4f);
    CHECK_NEAR(arena.world->middle(bar).x, 0.5f, 1e-4f);
    CHECK_NEAR(arena.world->velocity(bar).z, -1.f, 1e-3f);
    CHECK_NEAR(arena.world->velocity_at(bar, vec(2.f, 3.f, 0.f)).z, -4.f, 1e-3f);
    arena.run(1.f, [&] {
        CHECK(arena.at(bar).distance_to(vec(0.f, 3.f, 0.f)) < 0.01f);
        CHECK(arena.world->point(held).distance_to(vec(0.f, 3.f, 0.f)) < 1e-3f);
    });
    CHECK(arena.world->turning(bar).y > 0.5f);
}

TEST(solver, a_hinge_keeps_a_leaf_between_its_stops)
{
    const Arena arena(wide_floor());
    // A leaf of a door 1 m wide, held along its edge at x = 0.
    const Part leaf = box_part(vec(0.5f, 1.f, 0.03f), mWoodBox, vec(0.5f, 0.f, 0.f));
    const BodyId door = arena.add(leaf, 30.f, vec(0.f, 1.5f, 0.f));
    Solver::JointDesc desc;
    desc.kind = Solver::JointKind::hinge;
    desc.second = door;
    desc.at = vec(0.f, 1.5f, 0.f);
    desc.along = vec(0.f, 1.f, 0.f);
    desc.axes[0].limits = {-0.2f, 1.2f};
    const Solver::JointId hinge = arena.world->join(desc);
    CHECK_NEAR(arena.world->position(hinge, 0), 0.f, 1e-4f);

    float farthest = 0.f;
    const auto swing = [&](float turning) {
        // About the edge: the middle goes too.
        arena.world->set_velocity(door, vec(0.f, 0.f, -0.5f * turning), vec(0.f, turning, 0.f));
        farthest = arena.world->position(hinge, 0);
        arena.run(3.f, [&] {
            const float angle = arena.world->position(hinge, 0);
            farthest = turning > 0.f ? _max(farthest, angle) : _min(farthest, angle);
            CHECK(angle > -0.25f && angle < 1.25f);
            CHECK(arena.at(door).distance_to(vec(0.f, 1.5f, 0.f)) < 0.02f);
        });
    };
    swing(3.f);
    CHECK_NEAR(farthest, 1.2f, 0.05f);
    swing(-6.f);
    CHECK_NEAR(farthest, -0.2f, 0.05f);
    CHECK_NEAR(arena.world->direction(hinge, 0).y, 1.f, 1e-3f);

    // Brought to a speed by a motor strong enough, held in its place by the same one.
    arena.world->set_limits(hinge, 0, Solver::JointLimits::none());
    arena.world->set_drive(hinge, 0, {2.f, 1000.f});
    arena.run(0.5f);
    CHECK_NEAR(arena.world->speed(hinge, 0), 2.f, 0.05f);
    arena.world->set_drive(hinge, 0, {0.f, 1000.f});
    arena.run(0.2f);
    const float held = arena.world->position(hinge, 0);
    arena.world->push(door, vec(0.f, 0.f, 5.f), vec(1.f, 1.5f, 0.f));
    arena.run(0.5f);
    CHECK_NEAR(arena.world->position(hinge, 0), held, 0.01f);
    // A weak one gives way.
    arena.world->set_drive(hinge, 0, {5.f, 0.1f});
    arena.run(0.5f);
    CHECK(arena.world->speed(hinge, 0) < 0.1f);

    // Shut wherever the stops are put.
    arena.world->set_drive(hinge, 0, {});
    arena.world->set_limits(hinge, 0, {0.7f, 0.7f});
    arena.run(2.f);
    CHECK_NEAR(arena.world->position(hinge, 0), 0.7f, 0.01f);

    arena.world->unjoin(hinge);
    arena.run(1.f);
    CHECK(arena.at(door).y < 1.2f);
}

TEST(solver, a_slider_slides_and_turns)
{
    const Arena arena(wide_floor());
    const BodyId cabin = arena.add(box_part(vec(0.5f, 0.5f, 0.5f), mWoodBox), 50.f, vec(0.f, 3.f, 0.f));
    Solver::JointDesc desc;
    desc.kind = Solver::JointKind::slider;
    desc.second = cabin;
    desc.at = vec(0.f, 3.f, 0.f);
    desc.along = vec(0.f, 1.f, 0.f);
    desc.axes[0] = {{-1.f, 1.f}, {1.f, 5000.f}};
    const Solver::JointId rail = arena.world->join(desc);
    arena.run(0.5f);
    CHECK_NEAR(arena.world->speed(rail, 0), 1.f, 0.05f);
    arena.run(2.f);
    CHECK_NEAR(arena.at(cabin).y, 4.f, 0.02f);
    CHECK_NEAR(arena.world->position(rail, 0), 1.f, 0.02f);
    arena.world->set_drive(rail, 0, {});
    arena.run(2.f);
    CHECK_NEAR(arena.at(cabin).y, 2.f, 0.02f);
    CHECK_NEAR(arena.at(cabin).x, 0.f, 0.01f);

    // Its turn is locked until it is let go.
    arena.world->push(cabin, vec(0.f, 0.f, 100.f), vec(0.5f, 2.f, 0.f));
    arena.run(0.2f);
    CHECK_NEAR(arena.world->position(rail, 1), 0.f, 0.01f);
    arena.world->set_limits(rail, 1, {-0.5f, 0.5f});
    arena.world->push(cabin, vec(0.f, 0.f, 100.f), vec(0.5f, 2.f, 0.f));
    arena.run(1.f);
    CHECK(_abs(arena.world->position(rail, 1)) > 0.3f && _abs(arena.world->position(rail, 1)) < 0.55f);
}

TEST(solver, a_wheel_spins_and_is_steered)
{
    const Arena arena(wide_floor());
    const BodyId frame = arena.add(box_part(vec(0.5f, 0.1f, 0.5f), mIronBall), 100.f, vec(0.f, 3.f, 0.f),
        [](BodyDesc& desc) { desc.motion = Motion::still; });
    Fcylinder tyre;
    tyre.m_center = {};
    tyre.m_direction = vec(1.f, 0.f, 0.f);
    tyre.m_height = 0.2f;
    tyre.m_radius = 0.3f;
    const BodyId wheel = arena.add({tyre, mWoodBox}, 10.f, vec(1.f, 2.f, 0.f));

    Solver::JointDesc desc;
    desc.kind = Solver::JointKind::wheel;
    desc.first = frame;
    desc.second = wheel;
    desc.at = vec(1.f, 2.f, 0.f);
    desc.along = vec(1.f, 0.f, 0.f);
    desc.across = vec(0.f, 1.f, 0.f);
    desc.axes[0].drive = {5.f, 1000.f};
    desc.axes[1].limits = {-0.5f, 0.5f};
    desc.axes[1].drive = {1.f, 10000.f};
    desc.spring = {9810.f, 600.f};
    const Solver::JointId hub = arena.world->join(desc);

    // It hangs on its spring, and turns to the side as far as its stop, spinning all the time.
    arena.run(2.f);
    CHECK_NEAR(arena.at(wheel).x, 1.f, 0.005f);
    CHECK_NEAR(arena.at(wheel).y, 2.f - 10.f * g_free_bodies->gravity / 9810.f, 0.003f);
    CHECK_NEAR(arena.at(wheel).z, 0.f, 0.005f);
    CHECK_NEAR(arena.world->position(hub, 1), 0.5f, 0.02f);
    CHECK_NEAR(arena.world->speed(hub, 0), 5.f, 0.1f);
    const Fvector axis = arena.world->direction(hub, 0);
    CHECK_NEAR(axis.x, _cos(0.5f), 0.02f);
    CHECK_NEAR(axis.y, 0.f, 0.02f);

    // Straight again, wherever the spin has brought it.
    arena.world->set_limits(hub, 1, {0.f, 0.f});
    arena.world->set_drive(hub, 1, {});
    arena.run(1.f);
    CHECK_NEAR(arena.world->position(hub, 1), 0.f, 0.01f);
    CHECK_NEAR(arena.world->direction(hub, 0).x, 1.f, 0.01f);

    arena.world->unjoin(hub);
    arena.run(1.f);
    CHECK(arena.at(wheel).y < 1.f);
}

TEST(solver, a_vehicle_stands_drives_and_stops)
{
    const Arena arena(wide_field());
    const Cart cart(arena, place_at(vec(0.f, Cart::stands(), -50.f)));

    // It rests on its springs, and its wheels are where they stand.
    arena.run(6.f);
    CHECK_NEAR(cart.at().y, Cart::stands(), 0.01f);
    CHECK_NEAR(cart.at().z, -50.f, 0.01f);
    CHECK(!arena.world->awake(cart.body));
    for (u32 i = 0; i < 4; ++i)
    {
        const Solver::WheelState wheel = cart.vehicle->state(i);
        CHECK(wheel.stands, "%u", i);
        CHECK(wheel.material == mConcrete, "%u", i);
        CHECK_NEAR(wheel.load, 0.25f * Cart::mass * g_free_bodies->gravity, 100.f, "%u", i);
        CHECK_NEAR(arena.at(cart.wheels[i]).y, Cart::radius, 0.01f, "%u", i);
    }

    // The torque of the engine moves the cart and the rims of its wheels, up to the speed the engine turns at.
    constexpr float top = 30.f, torque = 700.f;
    const float rims = 4.f * 0.5f * Cart::wheel_mass;
    cart.work({}, {.drive = {top, torque}});
    arena.run(2.f);
    CHECK_NEAR(cart.speed(), 2.f * 2.f * torque / Cart::radius / (Cart::mass + rims), 0.3f);
    CHECK_NEAR(cart.vehicle->state(0).rate * Cart::radius, cart.speed(), 0.05f);
    CHECK_NEAR(cart.vehicle->state(3).slip, 0.f, 0.05f);
    arena.run(3.f);
    CHECK_NEAR(cart.speed(), top * Cart::radius, 0.2f);
    CHECK_NEAR(cart.at().x, 0.f, 0.05f);

    // Locked wheels stop it by the friction alone.
    const float from = cart.at().z, speed = cart.speed();
    cart.work({.brake = 10000.f}, {.brake = 10000.f});
    arena.run(0.2f);
    CHECK_NEAR(cart.vehicle->state(1).rate, 0.f, 0.01f);
    CHECK_NEAR(cart.vehicle->state(1).slip, cart.speed(), 0.05f);
    arena.run(3.f);
    CHECK_NEAR(cart.speed(), 0.f, 0.01f);
    CHECK_NEAR(cart.at().z - from, speed * speed / (2.f * g_free_bodies->gravity), 0.4f);
}

TEST(solver, a_vehicle_turns_where_its_wheels_point)
{
    const Arena arena(wide_field());
    const Cart cart(arena, place_at(vec(0.f, Cart::stands(), 0.f)));
    const Solver::WheelWork engine{.drive = {3.f / Cart::radius, 500.f}};
    Solver::WheelWork front = engine;
    front.steer = 0.3f;
    front.steer_rate = 1.f;
    cart.work(front, engine);
    arena.run(0.15f);
    CHECK_NEAR(cart.vehicle->state(0).steered, 0.15f, 0.02f);
    CHECK_NEAR(cart.vehicle->state(2).steered, 0.f, 0.001f);
    arena.run(4.f);
    CHECK_NEAR(cart.vehicle->state(0).steered, 0.3f, 0.001f);
    // To the right, about a point on the line of the rear axle.
    const Fmatrix place = arena.world->place(cart.body);
    Fvector rear;
    place.transform_tiny(rear, vec(0.f, 0.f, -0.5f * Cart::base));
    const float along = arena.world->velocity_at(cart.body, rear).dotproduct(place.k);
    CHECK_NEAR(along / arena.world->turning(cart.body).y, Cart::base / std::tan(0.3f), 0.85f); // the front wheels point alike: the
    // two do not agree about the point, and the one that bears more has its way
}

TEST(solver, a_vehicle_on_tracks_turns_on_the_spot)
{
    const Arena arena(wide_field());
    const Cart cart(arena, place_at(vec(0.f, Cart::stands(), 0.f)), true);
    // One wheel of each side is driven, and the belt turns the other.
    cart.vehicle->work(0, {.drive = {4.f, 8000.f}});
    cart.vehicle->work(1, {.drive = {-4.f, 8000.f}});
    arena.run(1.f);
    CHECK_NEAR(cart.vehicle->state(0).rate, 4.f, 0.05f);
    for (u32 side = 0; side < 2; ++side)
        CHECK_NEAR(cart.vehicle->state(side).rate, cart.vehicle->state(side + 2).rate, 1e-4f, "%u", side);
    CHECK(arena.world->turning(cart.body).y > 0.2f);
    CHECK_NEAR(cart.at().distance_to(vec(0.f, Cart::stands(), 0.f)), 0.f, 0.3f);
}

TEST(solver, a_vehicle_keeps_to_a_slope_and_climbs_a_kerb)
{
    Ground hill;
    hill.slope(vec(0.f, 0.f, 0.f), 10.f, 40.f, 20.f, mConcrete);
    {
        const Arena arena(hill);
        const float angle = deg2rad(20.f);
        Fmatrix place = Fidentity;
        place.j.set(0.f, _cos(angle), -_sin(angle));
        place.k.set(0.f, _sin(angle), _cos(angle));
        place.c = Fvector().mul(place.k, 20.f).mad(place.j, Cart::stands());
        const Cart cart(arena, place);
        const Solver::WheelWork brake{.brake = 10000.f};
        cart.work(brake, brake);
        arena.run(1.f);
        const Fvector parked = cart.at();
        arena.run(5.f);
        CHECK_NEAR(cart.at().distance_to(parked), 0.f, 0.01f);
        CHECK(!arena.world->awake(cart.body));
        // Let go, it rolls down by itself.
        cart.work({}, {});
        arena.run(1.f);
        CHECK_NEAR(cart.speed(), -g_free_bodies->gravity * _sin(angle) * Cart::mass / (Cart::mass + 40.f), 0.4f);
    }

    Ground street = wide_field();
    street.box(vec(-3.f, 0.f, 6.f), vec(3.f, 0.14f, 40.f), mBricks);
    street.box(vec(-3.f, 0.14f, 20.f), vec(3.f, 1.f, 22.f), mBricks);
    const Arena arena(street);
    const Cart cart(arena, place_at(vec(0.f, Cart::stands(), 0.f)));
    const Solver::WheelWork engine{.drive = {5.f / Cart::radius, 700.f}};
    cart.work(engine, engine);
    float highest = 0.f;
    arena.run(3.f, [&] { highest = std::max(highest, cart.at().y); });
    CHECK(cart.at().z > 9.f);
    CHECK_NEAR(cart.at().y, Cart::stands() + 0.14f, 0.05f);
    CHECK(highest < Cart::stands() + 0.5f, "%f", highest);
    // What is a wall for the wheels is met by the body.
    arena.run(5.f);
    CHECK(cart.at().z < 18.1f);
    CHECK_NEAR(cart.at().y, Cart::stands() + 0.14f, 0.1f);
}

TEST(solver, limbs_bend_as_far_as_their_joints)
{
    const Arena arena(wide_floor());
    SPHContactRules whole;
    whole.whole = &arena;
    // Three limbs in a row along x, thrown down on the floor.
    std::array<BodyId, 3> limbs;
    for (size_t i = 0; i < limbs.size(); ++i)
        limbs[i] = arena.add(box_part(vec(0.25f, 0.06f, 0.06f), mWoodBox), 5.f, vec(0.5f * float(i), 2.f, 0.f),
            [&](BodyDesc& desc) { desc.rules = whole; });
    std::array<Solver::JointId, 2> joints;
    for (size_t i = 0; i < joints.size(); ++i)
    {
        Solver::JointDesc desc;
        desc.first = limbs[i];
        desc.second = limbs[i + 1];
        desc.at = vec(0.5f * float(i) + 0.25f, 2.f, 0.f);
        desc.axes[0] = {{-0.3f, 0.3f}, {0.f, 0.5f}};
        desc.axes[1] = {{-0.1f, 0.4f}, {0.f, 0.5f}};
        desc.axes[2] = {{-1.f, 0.f}, {0.f, 0.5f}};
        joints[i] = arena.world->join(desc);
    }
    arena.world->set_velocity(limbs[0], vec(0.f, 3.f, 4.f), vec(5.f, 4.f, -3.f));
    arena.run(6.f, [&] {
        for (const Solver::JointId joint : joints)
        {
            // A blow may drive it past a stop for a moment.
            const float slack = arena.world->awake(limbs[0]) ? 0.5f : 0.03f;
            CHECK(_abs(arena.world->position(joint, 0)) < 0.3f + slack);
            CHECK(arena.world->position(joint, 1) > -0.1f - slack && arena.world->position(joint, 1) < 0.4f + slack);
            CHECK(arena.world->position(joint, 2) > -1.f - slack && arena.world->position(joint, 2) < slack);
        }
    });
    CHECK(arena.world->awake_count() == 0);
    for (size_t i = 0; i < joints.size(); ++i)
    {
        const Fmatrix before = arena.world->place(limbs[i]), after = arena.world->place(limbs[i + 1]);
        Fvector end, start;
        before.transform_tiny(end, vec(0.25f, 0.f, 0.f));
        after.transform_tiny(start, vec(-0.25f, 0.f, 0.f));
        CHECK(end.distance_to(start) < 0.01f);
        CHECK(arena.world->point(joints[i]).distance_to(end) < 0.01f);
        CHECK(arena.at(limbs[i]).y > 0.04f);
    }

    // The last limb goes over to the first one, and bends as it did.
    const float bent = arena.world->position(joints[1], 2);
    const BodyId other = arena.add(box_part(vec(0.05f, 0.05f, 0.05f), mWoodBox), 5.f, arena.at(limbs[1]),
        [&](BodyDesc& desc) { desc.rules = whole, desc.place = arena.world->place(limbs[1]); });
    arena.world->rejoin(joints[1], other);
    CHECK_NEAR(arena.world->position(joints[1], 2), bent, 1e-3f);
    arena.world->unjoin(joints[0]);
    arena.world->remove(limbs[1]);
    arena.run(1.f);
    CHECK(arena.world->point(joints[1]).distance_to(arena.at(other)) < 0.3f);
}

// An arm of 4 kg, half a metre long and held by its end, along x from where it hangs.
struct Arm
{
    static constexpr float mass = 4.f;
    static float weight() { return mass * g_free_bodies->gravity; }
    static constexpr float inertia = mass * (0.25f + 0.0064f) / 12.f + mass * 0.0625f; // about the end

    const Arena& arena;
    BodyId body;
    Solver::JointId joint;

    Arm(const Arena& over, Solver::JointKind kind, const Fvector& along, bool falls, BodyId first = BodyId::none)
        : arena(over)
    {
        body = arena.add(box_part(vec(0.25f, 0.04f, 0.04f), mWoodBox, vec(0.25f, 0.f, 0.f)), mass, vec(0.f, 3.f, 0.f),
            [&](BodyDesc& desc) { desc.falls = falls; });
        Solver::JointDesc desc;
        desc.kind = kind;
        desc.first = first;
        desc.second = body;
        desc.at = vec(0.f, 3.f, 0.f);
        desc.along = along;
        desc.across = vec(along.y, along.z, along.x);
        for (Solver::JointAxis& axis : desc.axes)
            axis.limits = Solver::JointLimits::none();
        joint = arena.world->join(desc);
    }

    void pull(u32 axis, float goal, float frequency, float most) const
    {
        arena.world->set_drive(
            joint, axis, {.most = most, .goal = goal, .frequency = frequency, .weight = inertia});
    }
    float angle() const { return arena.world->position(joint, 0); }
};

TEST(solver, a_muscle_comes_to_its_angle_and_stays)
{
    const Arena arena(wide_floor());
    const Arm arm(arena, Solver::JointKind::hinge, vec(0.f, 1.f, 0.f), false);
    arm.pull(0, 0.8f, 3.f, 1000.f);
    arena.run(0.1f);
    CHECK_NEAR(arm.angle(), 0.45f, 0.1f);
    arena.run(1.f, [&] { CHECK(arm.angle() < 0.82f); });
    CHECK_NEAR(arm.angle(), 0.8f, 0.005f);
    CHECK_NEAR(arena.world->speed(arm.joint, 0), 0.f, 0.01f);

    // No farther than the joint goes.
    arena.world->set_limits(arm.joint, 0, {-0.5f, 0.9f});
    arm.pull(0, 1.5f, 3.f, 1000.f);
    arena.run(1.f);
    CHECK_NEAR(arm.angle(), 0.9f, 0.02f);

    // Let go it is what it was: it goes on as it is pushed.
    arena.world->set_limits(arm.joint, 0, Solver::JointLimits::none());
    arena.world->set_drive(arm.joint, 0, {});
    arena.world->set_velocity(arm.body, vec(0.f, 0.f, 0.f), vec(0.f, 0.f, 0.f));
    const float rests = arm.angle();
    arena.run(0.5f);
    CHECK_NEAR(arm.angle(), rests, 0.01f);
}

TEST(solver, a_muscle_bears_a_load_as_far_as_it_can)
{
    const Arena arena(wide_floor());
    const Arm arm(arena, Solver::JointKind::hinge, vec(0.f, 0.f, 1.f), true);
    // It sinks until the spring bears the weight at the middle of the arm.
    const float stiffness = Arm::inertia * _sqr(PI_MUL_2 * 3.f);
    const float load = Arm::weight() * 0.25f;
    arm.pull(0, 0.f, 3.f, 1000.f);
    arena.run(2.f);
    const float sinks = arm.angle();
    CHECK_NEAR(sinks, -load * std::cos(sinks) / stiffness, 0.01f);

    // Weaker than the load it gives way ...
    float lowest = 0.f;
    arm.pull(0, 0.f, 3.f, 0.75f * load);
    arena.run(1.f, [&] { lowest = std::min(lowest, arm.angle()); });
    CHECK(lowest < -0.6f);
    // ... and takes it up again as soon as it is as strong as before.
    arm.pull(0, 0.f, 3.f, 1000.f);
    arena.run(2.f);
    CHECK_NEAR(arm.angle(), sinks, 0.01f);
}

TEST(solver, a_ball_comes_to_a_turn)
{
    const Arena arena(wide_floor());
    const Arm arm(arena, Solver::JointKind::ball, vec(1.f, 0.f, 0.f), false);
    Fmatrix goal;
    goal.setHPB(0.5f, -0.4f, 0.3f).c = vec(0.f, 3.f, 0.f);
    const auto angles = arena.world->angles(arm.joint, goal);
    for (u32 axis = 0; axis < angles.size(); ++axis)
        arm.pull(axis, angles[axis], 4.f, 1000.f);
    arena.run(1.5f);
    const Fmatrix stands = arena.world->place(arm.body);
    CHECK(stands.i.distance_to(goal.i) < 0.01f);
    CHECK(stands.j.distance_to(goal.j) < 0.01f);
    CHECK(stands.c.distance_to(goal.c) < 0.01f);
    for (u32 axis = 0; axis < angles.size(); ++axis)
        CHECK_NEAR(arena.world->position(arm.joint, axis), angles[axis], 0.01f);
}

TEST(solver, muscles_of_a_slow_game_do_not_shake)
{
    const Arena arena(wide_floor());
    const Arm upper(arena, Solver::JointKind::hinge, vec(0.f, 0.f, 1.f), true);
    const BodyId lower =
        arena.add(box_part(vec(0.25f, 0.03f, 0.03f), mWoodBox, vec(0.25f, 0.f, 0.f)), 2.f, vec(0.5f, 3.f, 0.f));
    Solver::JointDesc desc;
    desc.first = upper.body;
    desc.second = lower;
    desc.at = vec(0.5f, 3.f, 0.f);
    for (Solver::JointAxis& axis : desc.axes)
        axis.limits = {-1.f, 1.f};
    const Solver::JointId elbow = arena.world->join(desc);

    // Told where to be fifteen times a second, far away each time and by a spring that is stiff.
    const auto pull = [&](float goal) {
        upper.pull(0, goal, 8.f, 200.f);
        for (u32 axis = 0; axis < Solver::JointDesc::most_axes; ++axis)
            arena.world->set_drive(elbow, axis, {.most = 60.f, .goal = goal, .frequency = 8.f, .weight = 0.17f});
    };
    for (int frame = 0; frame < 45; ++frame)
    {
        pull(frame % 2 ? 0.6f : -0.6f);
        arena.run(1.f / 15.f, [&] {
            CHECK(_abs(upper.angle()) < 1.5f);
            const Fmatrix before = arena.world->place(upper.body);
            Fvector end;
            before.transform_tiny(end, vec(0.5f, 0.f, 0.f));
            CHECK(end.distance_to(arena.at(lower)) < 0.05f);
        });
    }
    pull(0.f);
    arena.run(2.f);
    arena.run(0.5f, [&] {
        CHECK(arena.world->turning(upper.body).magnitude() < 0.02f);
        CHECK(arena.world->turning(lower).magnitude() < 0.02f);
    });
}

TEST(solver, a_muscle_goes_over_with_its_joint)
{
    const Arena arena(wide_floor());
    const auto stand = [&] {
        return arena.add(box_part(vec(0.05f, 0.05f, 0.05f), mBricks), 1.f, vec(-0.1f, 3.f, 0.f),
            [](BodyDesc& desc) { desc.motion = Motion::still; });
    };
    const Arm arm(arena, Solver::JointKind::hinge, vec(0.f, 1.f, 0.f), false, stand());
    arm.pull(0, 0.6f, 3.f, 1000.f);
    arena.world->rejoin(arm.joint, stand());
    arena.run(1.f);
    CHECK_NEAR(arm.angle(), 0.6f, 0.01f);
}

TEST(solver, two_poses_tell_how_a_body_turns)
{
    const Arena arena(wide_floor());
    const BodyId body = arena.add(ball_part(0.2f, mWoodBox), 5.f, vec(0.f, 3.f, 0.f), [](BodyDesc& desc) {
        desc.falls = false;
        desc.place.setHPB(0.7f, 0.4f, -0.3f).c = vec(0.f, 3.f, 0.f);
    });
    for (const Fvector& turning : {vec(4.f, 0.f, 0.f), vec(0.f, -3.f, 0.f), vec(1.f, 2.f, -4.f)})
    {
        arena.world->set_velocity(body, vec(0.f, 0.f, 0.f), turning);
        const Fmatrix before = arena.world->place(body);
        arena.run(5.f * fixed_step);
        const Fvector told = turning_between(before, arena.world->place(body), 5.f * fixed_step);
        // The air takes a little of it.
        CHECK(told.distance_to(turning) < 0.1f * turning.magnitude());
    }
    // A large turn is told whole, and none is none.
    Fmatrix turned = Fidentity;
    turned.i = vec(std::cos(2.5f), std::sin(2.5f), 0.f);
    turned.j = vec(-std::sin(2.5f), std::cos(2.5f), 0.f);
    CHECK_NEAR(turning_between(Fidentity, turned, 1.f).z, 2.5f, 1e-3f);
    CHECK(turning_between(turned, turned, 0.1f).magnitude() < 1e-4f);
}

TEST(solver, a_body_tells_what_it_bears)
{
    const Arena arena(wide_floor());
    const Part crate = box_part(vec(0.25f, 0.25f, 0.25f), mWoodBox);
    const BodyId lying = arena.add(crate, 20.f, vec(0.f, 0.25f, 0.f));
    const BodyId hung = arena.add(crate, 20.f, vec(5.f, 3.f, 0.f));
    Solver::JointDesc desc;
    desc.second = hung;
    desc.at = vec(5.f, 3.2f, 0.f);
    desc.axes.fill({Solver::JointLimits::none(), {}});
    const Solver::JointId rope = arena.world->join(desc);
    const float weight = 20.f * g_free_bodies->gravity;
    arena.run(fixed_step); // before they rest
    for (const BodyId id : {lying, hung})
    {
        const Solver::Load& load = arena.world->load(id);
        CHECK_NEAR(load.force.y, weight, 0.02f * weight);
        CHECK_NEAR(load.force.x, 0.f, 1.f);
        CHECK_NEAR(load.torque.magnitude(), 0.f, 1.f);
    }
    CHECK(arena.world->load(lying).holds >= 3);
    CHECK(arena.world->load(hung).holds == 1);
    CHECK_NEAR(arena.world->hold(rope).y, weight, 0.02f * weight);

    // Free of the joint it bears nothing until it lands, and then many times its weight.
    arena.world->unjoin(rope);
    arena.run(0.3f, [&] { CHECK(arena.world->load(hung).force.magnitude() < 0.02f * weight); });
    float blow = 0.f;
    arena.run(4.f, [&] { blow = std::max(blow, arena.world->load(hung).force.y); });
    CHECK(blow > 10.f * weight);
    CHECK(!arena.world->awake(hung));
    CHECK(arena.world->load(hung).force.magnitude() == 0.f);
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
