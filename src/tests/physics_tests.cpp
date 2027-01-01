// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scenes the physics is held to (physics_stage.h): what a body, a ragdoll, a door, a car and a character do, in numbers.
// A speed is held to 2 %, the height of a jump to 2 cm, a place where something comes to rest to what the eye tells apart.
#include "physics_stage.h"

#include "Common/world/ControlIntent.h"
#include "xrGame/object/vehicles/WheelMover.h"
#include "xrNav/RoadPilot.h"
#include "xrNav/RoadSearch.h"
#include "xrNav/Turns.h"
#include "xrPhysics/IActivationShape.h"
#include "xrPhysics/IClimableObject.h"
#include "xrPhysics/IPHCapture.h"
#include "xrPhysics/IPHStaticGeomShell.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrPhysics/PHVehicle.h"
#include "xrPhysics/PHWorld.h"
#include "xrPhysics/Solver/SolverWorld.h"

#include <functional>

using namespace physics_stage;

namespace
{
Ground plain(u16 material = mConcrete, float half = 40.f)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, 0.f), half, material);
    return ground;
}

float flat_distance(const Fvector& a, const Fvector& b) { return _sqrt(_sqr(a.x - b.x) + _sqr(a.z - b.z)); }
float flat_speed(const Fvector& v) { return _sqrt(_sqr(v.x) + _sqr(v.z)); }
std::string named(const char* what, float number)
{
    char text[64];
    snprintf(text, sizeof(text), "%s_%g", what, number);
    return text;
}

// A body of one box, one ball or one drum.
void one_box(Body& body, const Fvector& half, float mass, u16 material = mWoodBox)
{
    Skeleton::box(body.skeleton.add("link", -1, vec(0.f, 0.f, 0.f), mass, material), half);
}
void one_ball(Body& body, float radius, float mass, u16 material = mIronBall)
{
    Skeleton::sphere(body.skeleton.add("link", -1, vec(0.f, 0.f, 0.f), mass, material), radius);
}
void one_drum(Body& body, float radius, float height, float mass, u16 material = mBarrel)
{
    Skeleton::cylinder(body.skeleton.add("link", -1, vec(0.f, 0.f, 0.f), mass, material), radius, height, vec(0.f, 1.f, 0.f));
}

// A man of 75 kg out of fifteen parts, standing: the joints and their limits are those of the game's stalkers, rounded.
void one_man(Body& body)
{
    Skeleton& s = body.skeleton;
    const auto part = [&](pcstr name, int parent, const Fvector& at, float mass, const Fvector& half, const Fvector& center) -> CBoneData& {
        CBoneData& bone = s.add(name, parent, at, mass, mCorpse);
        Skeleton::box(bone, half, center);
        if (parent >= 0)
            Skeleton::joint(bone, jtJoint, 1.f);
        return bone;
    };
    const auto limits = [](CBoneData& bone, float x0, float x1, float y0, float y1, float z0, float z1) {
        Skeleton::limit(bone, 0, x0, x1);
        Skeleton::limit(bone, 1, y0, y1);
        Skeleton::limit(bone, 2, z0, z1);
    };
    part("pelvis", -1, vec(0.f, 0.95f, 0.f), 12.f, vec(0.16f, 0.09f, 0.11f), vec(0.f, 0.f, 0.f));
    limits(part("spine", 0, vec(0.f, 0.1f, 0.f), 10.f, vec(0.15f, 0.1f, 0.1f), vec(0.f, 0.1f, 0.f)), -20.f, 40.f, -15.f, 15.f, -15.f, 15.f);
    limits(part("chest", 1, vec(0.f, 0.2f, 0.f), 14.f, vec(0.18f, 0.13f, 0.12f), vec(0.f, 0.13f, 0.f)), -20.f, 30.f, -15.f, 15.f, -15.f, 15.f);
    limits(part("head", 2, vec(0.f, 0.3f, 0.f), 5.f, vec(0.08f, 0.12f, 0.1f), vec(0.f, 0.13f, 0.f)), -30.f, 40.f, -40.f, 40.f, -20.f, 20.f);
    int side = 0;
    for (const float x : {-1.f, 1.f})
    {
        const auto n = [&](pcstr l, pcstr r) { return side ? r : l; };
        const int arm = int(s.bones.size());
        limits(part(n("l_arm", "r_arm"), 2, vec(0.24f * x, 0.2f, 0.f), 2.5f, vec(0.05f, 0.14f, 0.05f), vec(0.f, -0.14f, 0.f)), -90.f, 60.f, -40.f, 40.f, -60.f, 60.f);
        CBoneData& elbow = part(n("l_forearm", "r_forearm"), arm, vec(0.f, -0.29f, 0.f), 1.8f, vec(0.04f, 0.13f, 0.04f), vec(0.f, -0.13f, 0.f));
        Skeleton::limit(elbow, 0, -110.f, 0.f);
        CBoneData& wrist = part(n("l_hand", "r_hand"), arm + 1, vec(0.f, -0.27f, 0.f), 0.6f, vec(0.03f, 0.08f, 0.04f), vec(0.f, -0.08f, 0.f));
        Skeleton::limit(wrist, 0, -40.f, 40.f);
        const int thigh = int(s.bones.size());
        limits(part(n("l_thigh", "r_thigh"), 0, vec(0.1f * x, -0.08f, 0.f), 7.5f, vec(0.07f, 0.19f, 0.07f), vec(0.f, -0.2f, 0.f)), -80.f, 20.f, -20.f, 20.f, -25.f, 25.f);
        CBoneData& knee = part(n("l_calf", "r_calf"), thigh, vec(0.f, -0.41f, 0.f), 3.5f, vec(0.055f, 0.19f, 0.055f), vec(0.f, -0.2f, 0.f));
        Skeleton::limit(knee, 0, 0.f, 110.f);
        if (!side)
        {
            CBoneData& foot = part("l_foot", thigh + 1, vec(0.f, -0.4f, 0.f), 1.f, vec(0.045f, 0.03f, 0.12f), vec(0.f, -0.01f, 0.06f));
            Skeleton::limit(foot, 0, -25.f, 25.f);
        }
        ++side;
    }
}

// A car of 1200 kg: the body and four sprung wheels of 25 kg, the front ones steer. The engine and the brakes work at the
// wheels, as those of a chassis of the game do.
struct CarBody
{
    static constexpr pcstr names[]{"front_left", "front_right", "back_left", "back_right"};

    // `breaks_at`: the force that tears a wheel off, N; none: nothing does.
    explicit CarBody(const Fvector& at, float yaw_degrees = 0.f, float breaks_at = 0.f)
    {
        CBoneData& root = body.skeleton.add("body", -1, vec(0.f, 0.f, 0.f), 1200.f, mCarBody);
        Skeleton::box(root, vec(0.8f, 0.45f, 1.9f), vec(0.f, 0.35f, 0.f));
        root.center_of_mass = vec(0.f, 0.f, 0.f);
        for (const float z : {1.25f, -1.25f})
        {
            for (const float x : {-0.75f, 0.75f})
            {
                CBoneData& wheel = body.skeleton.add(names[body.skeleton.bones.size() - 1], 0, vec(x, -0.1f, z), 25.f, mCarWheel);
                // The axle is the bone's z, the steering axis its x: a wheel's bone lies on its side.
                Fmatrix turn;
                turn.i.set(0.f, 1.f, 0.f);
                turn.j.set(0.f, 0.f, 1.f);
                turn.k.set(1.f, 0.f, 0.f);
                turn.c = wheel.bind_transform.c;
                turn._14_ = turn._24_ = turn._34_ = 0.f;
                turn._44_ = 1.f;
                wheel.bind_transform = turn;
                Skeleton::cylinder(wheel, 0.33f, 0.2f, vec(0.f, 0.f, 1.f));
                Skeleton::joint(wheel, jtWheel);
                Skeleton::limit(wheel, 0, z > 0.f ? -35.f : 0.f, z > 0.f ? 35.f : 0.f);
                wheel.IK_data.spring_factor = 4.f;
                wheel.IK_data.damping_factor = 4.f;
                wheel.IK_data.ik_flags.set(SJointIKData::flBreakable, breaks_at > 0.f);
                wheel.IK_data.break_force = breaks_at;
                wheel.IK_data.break_torque = 1.0e9f;
            }
        }
        body.build(at, false, yaw_degrees);
        body.shell->set_DynamicScales(1.f, 1.f);
        body.shell->set_DynamicLimits(g_free_bodies->fastest, g_free_bodies->fastest_turn * 100.f);
    }

    Fmatrix place()
    {
        Fmatrix place;
        body.part("body").GetGlobalTransformDynamic(&place);
        return place;
    }
    Fvector position() const { return body.position(); }
    float speed() const { return body.velocity().magnitude(); }
    // How far the car leans from upright, in degrees.
    float lean() { return rad2deg(acosf(clampr(place().j.y, -1.f, 1.f))); }

    Body body;
};

// Every wheel is told by itself what to do.
struct TestCar : CarBody
{
    explicit TestCar(const Fvector& at, float yaw_degrees = 0.f, float breaks_at = 0.f) : CarBody(at, yaw_degrees, breaks_at)
    {
        std::array<SPHWheelDesc, 4> wheels;
        for (u16 i = 0; i < 4; ++i)
            wheels[i].bone = body.shell->get_JointByStoreOrder(i)->BoneID();
        vehicle = &body.shell->go_on_wheels(place(), wheels);
    }

    // The speed of the wheels' turning (rad/s) and the torque of each.
    void drive(float speed, float torque)
    {
        work.drive = {speed, torque};
        work.brake = 0.f;
        tell();
    }
    void brake(float torque)
    {
        work.drive = {};
        work.brake = torque;
        tell();
    }
    // To the right.
    void steer(float degrees)
    {
        steered = deg2rad(degrees);
        tell();
    }
    void tell()
    {
        for (u32 i = 0; i < 4; ++i)
        {
            work.steer = i < 2 ? steered : 0.f;
            work.steer_rate = 5.f;
            vehicle->work(i, work);
        }
    }

    CPHVehicle* vehicle{};
    Solver::WheelWork work;
    float steered{};
};

// The back wheels are driven and the front ones steer, or all of them are driven as two tracks. The configs of some vehicles
// name every wheel as one that steers, though the joints of the back ones do not turn.
ChassisDef chassis_of(CarBody& car, bool tracks, bool all_named)
{
    constexpr float a_turn_a_minute = PI_MUL_2 / 60.f;
    ChassisDef def;
    for (u16 i = 0; i < 4; ++i)
    {
        def.wheels.push_back({.bone = car.body.skeleton.LL_BoneID(CarBody::names[i]), .drives = tracks || i >= 2,
            .steers = !tracks && (all_named || i < 2), .brakes = true, .side = s8(!tracks ? 0 : i % 2 ? 1 : -1), .brake = 2000.f, .hand_brake = 3000.f});
    }
    def.friction = 5.f;
    def.steers_by = 1.5f;
    def.brakes_after = 0.5f;
    def.track_torque = 4000.f;

    DriveTrainDef& train = def.train.emplace();
    train.power = 48000.f;
    train.idles = 800.f * a_turn_a_minute;
    train.torque_at = 3000.f * a_turn_a_minute;
    train.power_at = 5000.f * a_turn_a_minute;
    train.tops = 6000.f * a_turn_a_minute;
    train.tank = 40.f;
    train.burns = 0.00002f;
    train.shifts_itself = true;
    train.gears = {{-14.f, 0.f, 0.f}, {14.f, 0.f, 5200.f * a_turn_a_minute},
        {8.f, 2500.f * a_turn_a_minute, 5500.f * a_turn_a_minute}, {4.8f, 2500.f * a_turn_a_minute, train.tops}};
    return def;
}

// The car as the game drives one: by its pedals.
struct DrivenCar : CarBody, private CPHUpdateObject
{
    explicit DrivenCar(const Fvector& at, bool tracks = false, bool all_named = false)
        : CarBody(at), def(chassis_of(*this, tracks, all_named)), train(*def.train), mover(def, &train, *body.shell, place())
    {
        Activate();
    }

    void drive(float throttle, float brake, float steer = 0.f)
    {
        mover.operate({.throttle = throttle, .brake = brake, .steer = steer});
    }

    const ChassisDef def;
    DriveTrain train;
    WheelMover mover;

private:
    void PhTune(float step) override { mover.step(step); }
    void PhDataUpdate(float) override {}
};
} // namespace

//
// Bodies
//
TEST(physics, falls)
{
    Stage stage("falls", plain());
    Body box, drum, ball;
    one_box(box, vec(0.25f, 0.25f, 0.25f), 20.f);
    one_drum(drum, 0.28f, 0.9f, 40.f);
    one_ball(ball, 0.1f, 5.f);
    box.build(vec(0.f, 3.25f, 0.f), false, 20.f);
    drum.build(vec(4.f, 0.75f, 0.f));
    ball.build(vec(8.f, 3.1f, 0.f));
    for (const Body* body : {&box, &drum, &ball})
        stage.watch(*body->shell);
    float hardest = 0.f, seconds = 0.f, landed = 0.f;
    for (; seconds < 4.f; seconds += frame_time)
    {
        stage.frame();
        hardest = _max(hardest, -box.velocity().y);
        if (!landed && box.position().y < 0.26f)
            landed = seconds;
    }
    stage.value("impact_speed", hardest, hardest * 0.02f);
    stage.value("landed_after", landed, 0.02f);
    stage.value("box_height", box.position().y, 0.01f);
    stage.value("box_drift", flat_distance(box.position(), vec(0.f, 0.f, 0.f)), 0.05f);
    stage.value("drum_height", drum.position().y, 0.01f);
    stage.value("drum_drift", flat_distance(drum.position(), vec(4.f, 0.f, 0.f)), 0.05f);
    stage.value("ball_height", ball.position().y, 0.01f);
    stage.holds("box_asleep", !box.shell->isEnabled());
    stage.holds("drum_asleep", !drum.shell->isEnabled());
    stage.holds("ball_asleep", !ball.shell->isEnabled());

    // Something moves a shell that sleeps, after it was looked at several times.
    Fmatrix seen, aside = Fidentity;
    aside.c.x = 1.f;
    for (int look = 0; look < 3; ++look)
        box.shell->InterpolateGlobalTransform(&seen);
    const Fvector moved_to = Fvector().add(seen.c, aside.c);
    box.shell->TransformPosition(aside);
    for (int look = 0; look < 3; ++look)
    {
        box.shell->InterpolateGlobalTransform(&seen);
        CHECK_NEAR(seen.c.distance_to(moved_to), 0.f, 1e-3f, "look %d", look);
    }
}

TEST(physics, tumbling_box_comes_to_rest)
{
    Stage stage("tumble", plain());
    Body box;
    one_box(box, vec(0.4f, 0.25f, 0.3f), 30.f);
    box.build(vec(0.f, 1.5f, 0.f), false, 30.f);
    stage.watch(*box.shell);
    box.throw_at(vec(4.f, 1.f, 0.f), vec(1.f, 2.f, -6.f));
    stage.value("settled_after", stage.settle(*box.shell, 12.f), 1.f);
    stage.value("height", box.position().y, 0.03f);
    stage.value("distance", flat_distance(box.position(), vec(0.f, 0.f, 0.f)), 0.6f);
}

// A bouncing material gives back its share of a speed over the one it starts at.
TEST(physics, bounces)
{
    Ground ground = plain(mBricks);
    Stage stage("bounces", ground);
    for (const float height : {1.f, 4.f, 8.f})
    {
        Body ball;
        one_ball(ball, 0.05f, 0.5f);
        ball.build(vec(0.f, 0.05f + height, 0.f));
        stage.watch(*ball.shell);
        float highest = 0.f;
        bool touched = false;
        for (float seconds = 0.f; seconds < 4.f; seconds += frame_time)
        {
            stage.frame();
            touched = touched || ball.velocity().y > 0.f;
            if (touched)
                highest = _max(highest, ball.position().y - 0.05f);
        }
        stage.value(named("back_from", height).c_str(), highest, _max(0.03f, highest * 0.1f));
        stage.forget();
    }
}

TEST(physics, grenade_rolls_and_stops)
{
    Ground ground = plain();
    ground.box(vec(-3.f, 0.f, 12.f), vec(3.f, 3.f, 12.5f), mBricks);
    Stage stage("grenade", ground);
    Body grenade;
    one_drum(grenade, 0.035f, 0.1f, 0.6f, mIronBall);
    grenade.build(vec(0.f, 1.6f, 0.f));
    stage.watch(*grenade.shell);
    grenade.shell->SetThrown();
    grenade.throw_at(vec(0.f, 6.f, 12.f), vec(5.f, 3.f, 1.f));
    float farthest = 0.f;
    for (float seconds = 0.f; seconds < 5.f; seconds += frame_time)
    {
        stage.frame();
        farthest = _max(farthest, grenade.position().z);
    }
    stage.value("farthest", farthest, 0.1f);
    stage.value("rest_z", grenade.position().z, 1.f);
    stage.value("rest_height", grenade.position().y, 0.03f);
    stage.value("rest_speed", grenade.velocity().magnitude(), 0.2f);
}

// A small body faster than its own size a step does not pass a sheet of triangles.
TEST(physics, fast_body_meets_a_thin_wall)
{
    Ground ground = plain();
    ground.quad(vec(-3.f, 0.f, 6.f), vec(-3.f, 4.f, 6.f), vec(3.f, 4.f, 6.f), vec(3.f, 0.f, 6.f), mConcrete);
    Stage stage("fast_body", ground);
    for (const float speed : {20.f, 60.f, 120.f})
    {
        Body bolt;
        one_box(bolt, vec(0.02f, 0.02f, 0.05f), 0.2f, mIronBall);
        bolt.build(vec(0.f, 1.5f, 0.f));
        stage.watch(*bolt.shell);
        bolt.shell->set_DynamicLimits(200.f, g_free_bodies->fastest_turn);
        bolt.shell->SetAirResistance(0.f, 0.f);
        bolt.shell->SetThrown();
        bolt.throw_at(vec(0.f, 0.f, speed));
        stage.run(1.5f);
        stage.holds(named("stopped_at", speed).c_str(), bolt.position().z < 6.05f);
        stage.forget();
    }
}

TEST(physics, slides)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, 0.f), 30.f, mConcrete);
    ground.floor(vec(100.f, 0.f, 0.f), 30.f, mEarthSlide);
    Stage stage("slides", ground);
    int place = 0;
    for (const pcstr name : {"concrete", "slippery"})
    {
        Body box;
        one_box(box, vec(0.3f, 0.2f, 0.3f), 40.f);
        const Fvector from = vec(100.f * float(place++), 0.2f, -20.f);
        box.build(from);
        stage.watch(*box.shell);
        stage.run(0.2f);
        box.throw_at(vec(0.f, 0.f, 6.f));
        const float seconds = stage.settle(*box.shell, 10.f), distance = box.position().z - from.z;
        stage.value((std::string("distance_") + name).c_str(), distance, _max(0.15f, distance * 0.1f));
        stage.value((std::string("settled_after_") + name).c_str(), seconds, 1.f);
        stage.forget();
    }
}

TEST(physics, stack_stands)
{
    Stage stage("stack", plain());
    std::vector<std::unique_ptr<Body>> boxes;
    for (int i = 0; i < 5; ++i)
    {
        Body& box = *boxes.emplace_back(std::make_unique<Body>());
        one_box(box, vec(0.3f, 0.2f, 0.3f), 25.f);
        box.build(vec(0.02f * float(i % 2), 0.21f + 0.41f * float(i), 0.f), false, 7.f * float(i));
        stage.watch(*box.shell);
    }
    stage.run(6.f);
    stage.value("top_height", boxes.back()->position().y, 0.04f);
    stage.value("top_drift", flat_distance(boxes.back()->position(), vec(0.f, 0.f, 0.f)), 0.1f);
    stage.value("top_speed", boxes.back()->velocity().magnitude(), 0.05f);
    stage.holds("asleep", !boxes.back()->shell->isEnabled());

    // The middle one is struck out of it a little, then altogether.
    const auto strike = [&](float speed) {
        boxes[2]->part("link").applyImpulse(vec(1.f, 0.f, 0.f), 25.f * speed);
        stage.run(4.f);
    };
    strike(5.f);
    stage.value("struck_out", boxes[2]->position().x, 0.15f);
    stage.value("struck_top_height", boxes.back()->position().y, 0.1f);
    strike(40.f);
    stage.holds("struck_top_fell", boxes.back()->position().y < 1.5f);
}

TEST(physics, bodies_on_slopes)
{
    for (const float degrees : {15.f, 30.f, 50.f})
    {
        Ground ground;
        ground.slope(vec(0.f, 0.f, 0.f), 10.f, 30.f, degrees, mConcrete);
        ground.floor(vec(0.f, 0.f, -20.f), 20.f, mConcrete);
        Stage stage(named("slope", degrees).c_str(), ground);
        Body box, ball;
        one_box(box, vec(0.25f, 0.25f, 0.25f), 20.f);
        one_ball(ball, 0.25f, 20.f, mWoodBox);
        const float slope = tanf(deg2rad(degrees)), up = 0.25f / cosf(deg2rad(degrees));
        box.build(vec(-3.f, 15.f * slope + up + 0.3f, 15.f));
        ball.build(vec(3.f, 15.f * slope + up + 0.01f, 15.f));
        stage.watch(*box.shell);
        stage.watch(*ball.shell);
        stage.run(2.f);
        const float ball_speed = ball.velocity().magnitude();
        stage.value("ball_speed", ball_speed, _max(0.1f, ball_speed * 0.05f));
        stage.value("box_slid", 15.f - box.position().z, _max(0.3f, (15.f - box.position().z) * 0.1f));
        stage.value("box_speed", box.velocity().magnitude(), _max(0.1f, box.velocity().magnitude() * 0.1f));
    }
}

// What a body passes through and what it does not.
TEST(physics, passable_ground)
{
    Ground ground = plain();
    ground.floor(vec(0.f, 2.f, 0.f), 5.f, mBush);
    Stage stage("passable", ground);
    Body box;
    one_box(box, vec(0.2f, 0.2f, 0.2f), 10.f);
    box.build(vec(0.f, 3.f, 0.f));
    Walker walker(Walker::actor, vec(2.f, 2.5f, 0.f));
    stage.watch(*box.shell);
    stage.watch(walker);
    for (int i = 0; i < 120; ++i)
    {
        walker.ask({});
        stage.frame();
    }
    stage.value("box_height", box.position().y, 0.02f);
    stage.value("actor_height", walker.position().y, 0.02f);
}

// The rules of two shells say whether they stop each other; who listens is told of what met once the step is over.
TEST(physics, meets_by_rules)
{
    Stage stage("meets_by_rules", plain());
    // Whether a crate comes to rest on another one.
    const auto stops = [&stage](const auto& lower_rule, const auto& upper_rule) {
        Body lower, upper;
        one_box(lower, vec(0.2f, 0.2f, 0.2f), 20.f);
        one_box(upper, vec(0.2f, 0.2f, 0.2f), 20.f);
        lower.build(vec(0.f, 0.2f, 0.f));
        upper.build(vec(0.f, 0.8f, 0.f));
        lower.shell->change_contact_rules([&](SPHContactRules& rules) { lower_rule(rules, upper); });
        upper.shell->change_contact_rules([&](SPHContactRules& rules) { upper_rule(rules, lower); });
        stage.run(1.f);
        return upper.position().y > 0.5f;
    };
    const auto common = [](SPHContactRules&, const Body&) {};
    const auto door = [](SPHContactRules& rules, const Body&) { rules.door = true; };
    const auto held = [](SPHContactRules& rules, const Body&) { rules.held_by_doors = true; };
    const auto thrown = [](SPHContactRules& rules, const Body& thrower) { rules.passes = &thrower; };
    stage.holds("stops_on_a_crate", stops(common, common));
    stage.holds("passes_its_thrower", !stops(common, thrown));
    stage.holds("passes_a_door", !stops(door, common));
    stage.holds("held_by_a_door", stops(door, held));

    // It falls through the ground, hears of it and is taken out of the world by its listener.
    static SPHContactEvent met;
    static int times;
    times = 0;
    Body ball;
    one_ball(ball, 0.1f, 5.f);
    ball.build(vec(0.f, 1.f, 0.f));
    ball.shell->change_contact_rules([](SPHContactRules& rules) { rules.ghost = true; });
    ball.shell->add_ContactEvent([](const SPHContactEvent& contact) {
        met = contact;
        ++times;
        static_cast<Body*>(contact.own.holder)->remove();
    });
    stage.run(1.f);
    stage.holds("told_of_the_ground", times > 0 && !met.other.shape && met.other.material_idx == mConcrete);
    stage.holds("met_from_above", met.normal.y > 0.99f && met.own_middle.y > 0.f);
    // Its weight over the way it has fallen, less what the air took.
    stage.holds("energy_of_the_fall", met.energy > 60.f && met.energy < 95.f);
    stage.holds("taken_out", !ball.shell);
}

//
// Joints
//
TEST(physics, hinge_swings)
{
    Stage stage("hinge", plain());
    Body body;
    Skeleton& s = body.skeleton;
    Skeleton::box(s.add("post", -1, vec(0.f, 0.f, 0.f), 50.f, mWoodBox), vec(0.1f, 0.1f, 0.1f));
    CBoneData& arm = s.add("arm", 0, vec(0.f, 0.f, 0.f), 10.f, mWoodBox);
    Skeleton::box(arm, vec(0.05f, 0.05f, 0.5f), vec(0.f, 0.f, 0.6f));
    Skeleton::joint(arm, jtJoint);
    Skeleton::limit(arm, 0, -170.f, 170.f);
    body.build(vec(0.f, 3.f, 0.f));
    body.part("post").Fix();
    body.shell->SetAirResistance(0.f, 0.f);
    stage.watch(*body.shell);
    CPhysicsElement& swinging = body.part("arm");
    float lowest = 3.f, farthest = 0.f, crossed = 0.f, period = 0.f;
    for (float seconds = 0.f; seconds < 6.f; seconds += frame_time)
    {
        const float before = Body::center(swinging).z;
        stage.frame();
        const Fvector at = Body::center(swinging);
        lowest = _min(lowest, at.y);
        farthest = _max(farthest, -at.z);
        // From one passing of the lowest point to the next one the same way is a period.
        if (before > 0.f && at.z <= 0.f)
        {
            if (crossed > 0.f && period == 0.f)
                period = seconds - crossed;
            if (crossed == 0.f)
                crossed = seconds;
        }
    }
    stage.value("lowest", lowest, 0.03f);
    stage.value("other_side", farthest, 0.08f);
    stage.value("period", period, 0.06f);
    stage.value("post_moved", Body::center(body.part("post")).distance_to(vec(0.f, 3.f, 0.f)), 0.01f);
}

TEST(physics, joint_limits_hold)
{
    Stage stage("limits", plain());
    Body body;
    Skeleton& s = body.skeleton;
    Skeleton::box(s.add("post", -1, vec(0.f, 0.f, 0.f), 50.f, mWoodBox), vec(0.1f, 0.1f, 0.1f));
    CBoneData& arm = s.add("arm", 0, vec(0.f, 0.f, 0.f), 10.f, mWoodBox);
    Skeleton::box(arm, vec(0.05f, 0.05f, 0.5f), vec(0.f, 0.f, 0.6f));
    Skeleton::joint(arm, jtJoint);
    Skeleton::limit(arm, 0, -30.f, 30.f);
    body.build(vec(0.f, 3.f, 0.f));
    body.part("post").Fix();
    stage.watch(*body.shell);
    stage.run(4.f);
    const Fvector hangs = Body::center(body.part("arm"));
    stage.value("rest_angle", rad2deg(atan2f(3.f - hangs.y, hangs.z)), 1.5f);
    stage.value("joint_angle", rad2deg(body.shell->get_Joint("arm")->GetAxisAngle(0)), 1.5f);
    // Thrown up it stops at the other limit.
    body.part("arm").applyImpulse(vec(0.f, 1.f, 0.f), 150.f);
    float highest = 0.f;
    for (int i = 0; i < 60; ++i)
    {
        stage.frame();
        const Fvector at = Body::center(body.part("arm"));
        highest = _max(highest, rad2deg(atan2f(at.y - 3.f, at.z)));
    }
    stage.value("highest_angle", highest, 4.f);

    // A number that names no axis answers nothing, one past the last axis is the last.
    CPhysicsJoint& joint = *body.shell->get_Joint("arm");
    float first = 1.f, second = 1.f, last_first = 0.f, last_second = 0.f;
    joint.GetMaxForceAndVelocity(first, second, -7);
    CHECK(first == 0.f && second == 0.f);
    first = second = 1.f;
    joint.GetLimits(first, second, -7);
    CHECK(first == 0.f && second == 0.f);
    joint.GetLimits(first, second, 7);
    joint.GetLimits(last_first, last_second, 2);
    CHECK(first == last_first && second == last_second);
}

// The door of the game: a leaf on a vertical hinge with friction, its frame fixed.
TEST(physics, door)
{
    const auto build = [](Body& body, float friction) {
        Skeleton& s = body.skeleton;
        Skeleton::box(s.add("frame", -1, vec(0.f, 0.f, 0.f), 100.f, mWoodBox), vec(0.02f, 1.f, 0.02f), vec(-0.05f, 1.05f, 0.f));
        CBoneData& leaf = s.add("door", 0, vec(0.02f, 0.f, 0.f), 40.f, mWoodBox);
        Skeleton::box(leaf, vec(0.48f, 1.f, 0.03f), vec(0.5f, 1.05f, 0.f));
        Skeleton::joint(leaf, jtJoint, friction);
        Skeleton::limit(leaf, 1, -100.f, 100.f);
        body.build(vec(0.f, 0.f, 0.f));
        body.part("frame").Fix();
    };
    const auto angle = [](Body& body) { return rad2deg(_abs(body.shell->get_Joint("door")->GetAxisAngle(0))); };

    Ground ground = plain();
    ground.box(vec(-4.f, 0.f, -0.1f), vec(-0.12f, 2.5f, 0.1f), mBricks);
    ground.box(vec(1.1f, 0.f, -0.1f), vec(4.f, 2.5f, 0.1f), mBricks);
    {
        Stage stage("door_pushed", ground);
        Body door;
        build(door, 15.f);
        stage.watch(*door.shell);
        stage.run(1.f);
        stage.value("shut", angle(door), 1.f);
        Walker walker(Walker::actor, vec(0.55f, 0.f, -2.f));
        stage.watch(walker);
        float seconds = 0.f;
        for (; seconds < 6.f && walker.position().z < 1.f; seconds += frame_time)
        {
            walker.ask(vec(0.f, 0.f, 2.3f));
            stage.frame();
        }
        stage.holds("walked_through", walker.position().z >= 1.f);
        stage.value("through_after", seconds, 0.4f);
        stage.value("opened", angle(door), 15.f);
        stage.value("actor_drift", walker.position().x - 0.55f, 0.25f);
    }
    {
        Stage stage("door_struck", ground);
        Body door;
        build(door, 15.f);
        stage.watch(*door.shell);
        door.part("door").applyImpulseTrace(vec(0.9f, 1.f, 0.f), vec(0.f, 0.f, 1.f), 60.f, 1);
        stage.run(3.f);
        stage.value("opened", angle(door), 10.f);
        stage.value("speed", door.part("door").getRadius() * _abs(door.shell->get_Joint("door")->GetAxisAngleRate(0)), 0.1f);
    }
}

TEST(physics, slider_moves_between_its_limits)
{
    Stage stage("slider", plain());
    Body body;
    Skeleton& s = body.skeleton;
    Skeleton::box(s.add("post", -1, vec(0.f, 0.f, 0.f), 50.f, mWoodBox), vec(0.1f, 0.1f, 0.1f));
    CBoneData& car = s.add("slide", 0, vec(0.f, -0.3f, 0.f), 10.f, mWoodBox);
    Skeleton::box(car, vec(0.1f, 0.1f, 0.1f));
    Skeleton::joint(car, jtSlider, 40.f);
    car.IK_data.limits[0].limit.set(-0.5f, 0.5f);
    car.IK_data.limits[1].limit.set(0.f, 0.f);
    body.build(vec(0.f, 3.f, 0.f));
    body.part("post").Fix();
    stage.watch(*body.shell);
    const Fvector from = Body::center(body.part("slide"));
    const auto push = [&](float to) {
        body.part("slide").applyImpulse(vec(0.f, 0.f, to), 30.f);
        float reach = 0.f;
        for (int i = 0; i < 120; ++i)
        {
            stage.frame();
            reach = _max(reach, (Body::center(body.part("slide")).z - from.z) * to);
        }
        return reach;
    };
    stage.value("forward", push(1.f), 0.03f);
    stage.value("back", push(-1.f), 0.03f);
    const Fvector at = Body::center(body.part("slide"));
    stage.value("rest", at.z - from.z, 0.1f);
    stage.value("sideways", _abs(at.x - from.x), 0.02f);
    stage.value("fell", from.y - at.y, 0.02f);
}

// A rope of links on ball joints with a load at its end.
TEST(physics, rope)
{
    Stage stage("rope", plain());
    Body body;
    Skeleton& s = body.skeleton;
    Skeleton::box(s.add("hook", -1, vec(0.f, 0.f, 0.f), 50.f, mWoodBox), vec(0.05f, 0.05f, 0.05f));
    constexpr int links = 10;
    static constexpr pcstr names[links]{"l0", "l1", "l2", "l3", "l4", "l5", "l6", "l7", "l8", "l9"};
    for (int i = 0; i < links; ++i)
    {
        const bool last = i == links - 1;
        CBoneData& link = s.add(names[i], i, vec(0.f, 0.f, i ? 0.25f : 0.f), last ? 5.f : 1.f, mWoodBox);
        Skeleton::box(link, last ? vec(0.12f, 0.12f, 0.12f) : vec(0.02f, 0.02f, 0.1f), vec(0.f, 0.f, 0.13f));
        Skeleton::joint(link, jtCloth);
    }
    body.build(vec(0.f, 6.f, 0.f));
    body.part("hook").Fix();
    stage.watch(*body.shell);
    float longest = 0.f;
    for (float seconds = 0.f; seconds < 8.f; seconds += frame_time)
    {
        stage.frame();
        longest = _max(longest, Body::center(body.part("l9")).distance_to(vec(0.f, 6.f, 0.f)));
    }
    const Fvector load = Body::center(body.part("l9"));
    stage.value("longest", longest, 0.15f);
    stage.value("load_height", load.y, 0.25f);
    stage.value("load_speed", [&] { Fvector v; body.part("l9").get_LinearVel(v); return v.magnitude(); }(), 0.8f);
}

// What breaks and what does not: a joint and a rigid part, each with the strength of the game's breakable things.
// A joint that nothing breaks gives by order: a limb comes off a body with all that hangs on it, then the hand off the limb.
TEST(physics, joints_broken_by_order)
{
    Stage stage("by_order", plain());
    Body body;
    Skeleton& s = body.skeleton;
    Skeleton::box(s.add("trunk", -1, vec(0.f, 0.f, 0.f), 40.f, mWoodBox), vec(0.2f, 0.2f, 0.3f));
    const auto limb = [&](const char* name, const int parent, const Fvector& at, const Fvector& middle) {
        CBoneData& bone = s.add(name, parent, at, 4.f, mWoodBox);
        Skeleton::box(bone, vec(0.14f, 0.05f, 0.05f), middle);
        Skeleton::joint(bone, jtJoint);
        Skeleton::limit(bone, 2, -20.f, 20.f);
    };
    limb("arm", 0, vec(0.22f, 0.f, 0.f), vec(0.15f, 0.f, 0.f));
    limb("hand", 1, vec(0.32f, 0.f, 0.f), vec(0.15f, 0.f, 0.f));
    limb("other", 0, vec(-0.22f, 0.f, 0.f), vec(-0.15f, 0.f, 0.f));
    body.build(vec(0.f, 1.5f, 0.f));
    stage.watch(*body.shell);
    for (int i = 0; i < 10; ++i)
        stage.frame();
    CHECK(!body.shell->isFractured());
    CHECK(!body.shell->BreakJoint(0)); // the trunk hangs on nothing
    CHECK(body.shell->BreakJoint(1));
    CHECK(body.shell->isFractured());
    stage.forget();

    PHSHELL_PAIR_VECTOR parts;
    body.shell->SplitProcess(parts);
    CHECK(parts.size() == 1);
    CHECK(parts[0].second == 1);
    CPhysicsShell* const arm = parts[0].first;
    CHECK(arm->get_ElementsNumber() == 2 && body.shell->get_ElementsNumber() == 2);
    CHECK(arm->get_JointsNumber() == 1 && body.shell->get_JointsNumber() == 1);
    CHECK(!body.shell->isFractured());
    arm->set_PhysicsRefObject(&body);
    arm->Enable();
    stage.run(0.5f);

    // What has come off comes apart in its turn.
    CHECK(!arm->BreakJoint(3));
    CHECK(arm->BreakJoint(2));
    PHSHELL_PAIR_VECTOR hands;
    arm->SplitProcess(hands);
    CHECK(hands.size() == 1 && hands[0].second == 2);
    CHECK(arm->get_ElementsNumber() == 1 && hands[0].first->get_ElementsNumber() == 1);
    hands[0].first->set_PhysicsRefObject(&body);
    hands[0].first->Enable();
    stage.run(1.f);
    CHECK(std::isfinite(body.position().y));
    destroy_physics_shell(hands[0].first);
    destroy_physics_shell(parts[0].first);
}

// A hand is a part of the body of its forearm, and a finger has no form at all.
TEST(physics, ends_cut_off)
{
    Stage stage("cut_off", plain());
    Body body;
    Skeleton& s = body.skeleton;
    Skeleton::box(s.add("trunk", -1, vec(0.f, 0.f, 0.f), 40.f, mWoodBox), vec(0.2f, 0.2f, 0.3f));
    CBoneData& arm = s.add("arm", 0, vec(0.22f, 0.f, 0.f), 4.f, mWoodBox);
    Skeleton::box(arm, vec(0.14f, 0.05f, 0.05f), vec(0.15f, 0.f, 0.f));
    Skeleton::joint(arm, jtJoint);
    const auto end = [&](const char* name, const int parent, const Fvector& at, const Fvector& half) -> CBoneData& {
        CBoneData& bone = s.add(name, parent, at, 1.f, mWoodBox);
        bone.obb.m_rotate.identity();
        bone.obb.m_translate = vec(half.x, 0.f, 0.f);
        bone.obb.m_halfsize = half;
        return bone;
    };
    Skeleton::box(end("hand", 1, vec(0.3f, 0.f, 0.f), vec(0.05f, 0.02f, 0.04f)), vec(0.05f, 0.03f, 0.04f), vec(0.05f, 0.f, 0.f));
    end("finger", 2, vec(0.1f, 0.f, 0.f), vec(0.04f, 0.01f, 0.01f));
    body.build(vec(0.f, 1.5f, 0.f));
    stage.watch(*body.shell);
    for (int i = 0; i < 10; ++i)
        stage.frame();

    const u16 forms = body.shell->get_ElementByStoreOrder(1)->numberOfGeoms();
    CHECK(forms == 2);
    const auto box_of = [&](const u16 bone) { return branch_box(s.LL_GetData(bone)); };
    CHECK(!body.shell->CutOff(0, box_of(2), 0) && !body.shell->CutOff(1, box_of(2), 1)); // they have bodies of their own
    CHECK(body.shell->CutOff(3, box_of(3), 0x103) && body.shell->CutOff(2, box_of(2), 2));
    CHECK(body.shell->isFractured());
    CHECK(body.shell->BreakJoint(1));
    stage.forget();
    PHSHELL_PAIR_VECTOR parts;
    body.shell->SplitProcess(parts);
    CHECK(!body.shell->isFractured());
    CHECK(parts.size() == 3 && parts[0].second == 0x103 && parts[1].second == 2 && parts[2].second == 1);
    CHECK(parts[2].first->get_ElementByStoreOrder(0)->numberOfGeoms() == 1);
    for (const auto& [part, number] : parts)
    {
        CHECK(part->get_ElementsNumber() == 1 && part->get_ElementByStoreOrder(0)->numberOfGeoms() == 1);
        CHECK(part->getMass() >= 0.049f);
        part->set_PhysicsRefObject(&body);
        part->Enable();
    }
    stage.run(1.5f);
    for (const auto& [part, number] : parts)
    {
        Fvector at;
        part->get_ElementByStoreOrder(0)->GetGlobalPositionDynamic(&at);
        CHECK(std::isfinite(at.y) && at.y > -0.05f && at.y < 1.f, "%u is at %g", number, at.y);
        destroy_physics_shell(const_cast<CPhysicsShell*&>(part));
    }
}

TEST(physics, breakable_parts)
{
    for (const float height : {0.3f, 6.f})
    {
        Stage stage(named("breaks", height).c_str(), plain());
        Body body;
        Skeleton& s = body.skeleton;
        Skeleton::box(s.add("trunk", -1, vec(0.f, 0.f, 0.f), 20.f, mWoodBox), vec(0.2f, 0.2f, 0.2f));
        CBoneData& plank = s.add("plank", 0, vec(0.2f, 0.f, 0.f), 6.f, mWoodBox);
        Skeleton::box(plank, vec(0.3f, 0.04f, 0.1f), vec(0.32f, 0.f, 0.f));
        plank.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
        plank.IK_data.break_force = 3000.f;
        plank.IK_data.break_torque = 1000.f;
        CBoneData& lid = s.add("lid", 0, vec(-0.2f, 0.f, 0.f), 4.f, mWoodBox);
        Skeleton::box(lid, vec(0.2f, 0.03f, 0.1f), vec(-0.22f, 0.f, 0.f));
        Skeleton::joint(lid, jtJoint);
        Skeleton::limit(lid, 2, -20.f, 20.f);
        lid.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
        lid.IK_data.break_force = 800.f;
        lid.IK_data.break_torque = 400.f;
        body.build(vec(0.f, height, 0.f));
        stage.watch(*body.shell);
        float broken_after = 0.f, seconds = 0.f;
        for (; seconds < 3.f; seconds += frame_time)
        {
            stage.frame();
            if (!broken_after && body.shell->isFractured())
            {
                broken_after = seconds;
                break;
            }
        }
        stage.holds("broken", broken_after > 0.f);
        stage.value("broken_after", broken_after, 0.05f);
        stage.forget();
        if (body.shell->isFractured())
        {
            // The parts live on as shells of their own.
            PHSHELL_PAIR_VECTOR parts;
            body.shell->SplitProcess(parts);
            stage.value("parts", float(parts.size()), 0.f);
            for (auto& [part, bone] : parts)
            {
                part->set_PhysicsRefObject(&body);
                part->Enable();
            }
            stage.run(2.f);
            for (size_t i = 0; i < parts.size(); ++i)
            {
                stage.value(named("part_height", float(i)).c_str(), parts[i].first->get_ElementByStoreOrder(0)->mass_Center().y, 0.15f);
                destroy_physics_shell(parts[i].first);
            }
            stage.value("trunk_height", body.position().y, 0.1f);
        }
    }
}

// A blow breaks a part off, whichever of the two it lands on, and the lighter part gives way to less.
TEST(physics, blow_breaks_a_part_off)
{
    Stage stage("breaks_by_blow", plain());
    for (const bool on_plank : {false, true})
    {
        float least = 0.f;
        for (float impulse = 20.f; !least && impulse < 20000.f; impulse *= 1.05f)
        {
            Body body;
            Skeleton& s = body.skeleton;
            Skeleton::box(s.add("trunk", -1, vec(0.f, 0.f, 0.f), 20.f, mWoodBox), vec(0.2f, 0.2f, 0.2f));
            CBoneData& plank = s.add("plank", 0, vec(0.2f, 0.f, 0.f), 6.f, mWoodBox);
            Skeleton::box(plank, vec(0.3f, 0.04f, 0.1f), vec(0.32f, 0.f, 0.f));
            plank.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
            plank.IK_data.break_force = 3000.f;
            plank.IK_data.break_torque = 1000.f;
            body.build(vec(0.f, 3.f, 0.f), false, 30.f);
            stage.run(0.05f);
            body.shell->applyImpulseTrace(vec(0.f, 0.f, 0.f), vec(0.f, 1.f, 0.f), impulse, on_plank);
            stage.run(0.05f);
            if (body.shell->isFractured())
                least = impulse;
        }
        stage.value(on_plank ? "on_the_plank" : "on_the_trunk", least, least * 0.06f);
    }
}

// The least speed of a landing that breaks a thing: a crate that comes down on its bottom, an edge, a corner or its plank,
// and two boards on a joint. The strengths are the commonest of the game's.
TEST(physics, landing_breaks_things)
{
    Stage stage("breaks_by_landing", plain());
    const auto crate = [](Skeleton& s) {
        Skeleton::box(s.add("trunk", -1, vec(0.f, 0.f, 0.f), 14.f, mWoodBox), vec(0.25f, 0.25f, 0.25f));
        CBoneData& plank = s.add("plank", 0, vec(0.f, 0.25f, 0.f), 6.f, mWoodBox);
        Skeleton::box(plank, vec(0.25f, 0.02f, 0.25f), vec(0.f, 0.02f, 0.f));
        plank.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
        plank.IK_data.break_force = 100.f;
        plank.IK_data.break_torque = 500.f;
    };
    const auto boards = [](Skeleton& s) {
        Skeleton::box(s.add("board", -1, vec(0.f, 0.f, 0.f), 15.f, mWoodBox), vec(0.5f, 0.03f, 0.1f), vec(-0.5f, 0.f, 0.f));
        CBoneData& other = s.add("other", 0, vec(0.f, 0.f, 0.f), 15.f, mWoodBox);
        Skeleton::box(other, vec(0.5f, 0.03f, 0.1f), vec(0.52f, 0.f, 0.f));
        Skeleton::joint(other, jtJoint);
        for (int axis = 0; axis < 3; ++axis)
            Skeleton::limit(other, axis, -5.f, 5.f);
        other.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
        other.IK_data.break_force = 2500.f;
        other.IK_data.break_torque = 10000.f;
    };
    struct Landing
    {
        pcstr name;
        bool is_crate;
        float pitch, roll;
    };
    for (const Landing& landing : {Landing{"crate_on_its_bottom", true, 0.f, 0.f}, Landing{"crate_on_an_edge", true, 0.f, 45.f},
             Landing{"crate_on_a_corner", true, 35.f, 45.f}, Landing{"crate_on_its_plank", true, 180.f, 0.f},
             Landing{"boards_flat", false, 0.f, 0.f}, Landing{"boards_on_an_end", false, 0.f, 60.f}})
    {
        // A millimetre over the ground: what it falls by itself adds nothing to its speed.
        Fmatrix turned;
        turned.setHPB(0.3f, deg2rad(landing.pitch), deg2rad(landing.roll));
        Fbox size;
        landing.is_crate ? size.set(-0.25f, -0.25f, -0.25f, 0.25f, 0.29f, 0.25f) : size.set(-1.f, -0.03f, -0.1f, 1.02f, 0.03f, 0.1f);
        turned.c = vec(2.f, 0.001f - size.xform(turned).vMin.y, 2.f);

        float least = 0.f;
        for (float speed = 0.05f; !least && speed < 60.f; speed *= 1.04f)
        {
            Body body;
            landing.is_crate ? crate(body.skeleton) : boards(body.skeleton);
            body.build(turned.c);
            body.shell->SetGlTransformDynamic(turned);
            body.throw_at(vec(0.f, -speed, 0.f));
            stage.run(0.2f);
            if (body.shell->isFractured())
                least = speed;
        }
        stage.value(landing.name, least, least * 0.08f);
    }
}

// The least blow that tears the leaf of a gate off its hinge, at its free edge: the way it opens, against its stop and
// from above. The leaf is the heaviest of the game's breakable ones. The last one hangs on a joint of three axes, which the
// solver holds by a ball and a motor.
TEST(physics, blow_tears_a_gate_off)
{
    Stage stage("breaks_a_gate", plain());
    struct Blow
    {
        pcstr name;
        Fvector way;
        bool three_axes;
    };
    for (const Blow& blow : {Blow{"opening", vec(0.f, 0.f, 1.f), false}, Blow{"against_the_stop", vec(0.f, 0.f, -1.f), false},
             Blow{"from_above", vec(0.f, -1.f, 0.f), false}, Blow{"three_axes_opening", vec(0.f, 0.f, 1.f), true}})
    {
        float least = 0.f;
        for (float impulse = 50.f; !least && impulse < 1000000.f; impulse *= 1.05f)
        {
            Body gate;
            Skeleton& s = gate.skeleton;
            Skeleton::box(s.add("post", -1, vec(0.f, 0.f, 0.f), 100.f, mMetal), vec(0.05f, 1.2f, 0.05f), vec(-0.1f, 1.4f, 0.f));
            CBoneData& leaf = s.add("leaf", 0, vec(0.f, 0.f, 0.f), 200.f, mMetal);
            Skeleton::box(leaf, vec(2.2f, 1.1f, 0.05f), vec(2.27f, 1.4f, 0.f));
            Skeleton::joint(leaf, jtJoint);
            Skeleton::limit(leaf, 1, -100.f, 0.f);
            if (blow.three_axes)
            {
                Skeleton::limit(leaf, 0, -5.f, 5.f);
                Skeleton::limit(leaf, 2, -5.f, 5.f);
            }
            leaf.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
            leaf.IK_data.break_force = 10000.f;
            leaf.IK_data.break_torque = 2500.f;
            gate.build(vec(0.f, 0.f, 0.f));
            gate.part("post").Fix();
            stage.run(0.1f);
            gate.part("leaf").applyImpulseTrace(vec(4.4f, 1.4f, 0.f), blow.way, impulse, 1);
            stage.run(0.2f);
            if (gate.shell->isFractured())
                least = impulse;
        }
        stage.value(blow.name, least, least * 0.08f);
    }
}

//
// Ragdolls
//
TEST(physics, ragdoll_settles)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, 0.f), 20.f, mConcrete);
    ground.stairs(vec(0.f, 0.f, 3.f), 3.f, 0.18f, 0.3f, 12, mConcrete);
    Stage stage("ragdoll", ground);
    struct Fall
    {
        pcstr name;
        Fvector at, push;
    };
    for (const Fall& fall : {Fall{"stands", vec(-8.f, 0.05f, 0.f), vec(0.f, 0.f, 60.f)}, Fall{"high", vec(-8.f, 3.f, -8.f), vec(40.f, 0.f, 0.f)},
             Fall{"stairs", vec(0.f, 2.1f, 5.6f), vec(0.f, 0.f, -150.f)}})
    {
        Body man;
        one_man(man);
        man.build(fall.at);
        stage.watch(*man.shell);
        man.shell->SetRagDoll();
        man.part("chest").applyImpulse(Fvector().normalize(fall.push), fall.push.magnitude());
        const std::string name = fall.name;
        const float seconds = stage.settle(*man.shell, 15.f);
        const Fvector pelvis = man.position();
        stage.value((name + "_settled_after").c_str(), seconds, 3.f);
        stage.holds((name + "_asleep").c_str(), !man.shell->isEnabled());
        stage.value((name + "_height").c_str(), pelvis.y, 0.15f);
        stage.value((name + "_moved").c_str(), flat_distance(pelvis, fall.at), 0.6f);
        // Nothing of the body is torn off: the hands and the foot stay within the reach of a man.
        float reach = 0.f;
        for (const pcstr part : {"l_hand", "r_hand", "l_foot", "r_calf", "head"})
            reach = _max(reach, Body::center(man.part(part)).distance_to(pelvis));
        stage.value((name + "_reach").c_str(), reach, 0.35f);
        stage.forget();
    }
}

TEST(physics, ragdoll_is_struck)
{
    Stage stage("ragdoll_struck", plain());
    Body man;
    one_man(man);
    man.build(vec(0.f, 0.05f, 0.f));
    man.shell->SetRagDoll();
    stage.watch(*man.shell);
    stage.settle(*man.shell, 15.f);
    const Fvector lay = Body::center(man.part("chest"));
    man.shell->applyImpulseTrace(vec(0.f, 0.f, 0.f), vec(1.f, 0.2f, 0.f), 250.f, 2);
    float fastest = 0.f;
    for (int i = 0; i < 180; ++i)
    {
        stage.frame();
        Fvector v;
        man.part("chest").get_LinearVel(v);
        fastest = _max(fastest, v.magnitude());
    }
    stage.value("fastest", fastest, fastest * 0.15f);
    stage.value("moved", flat_distance(Body::center(man.part("chest")), lay), 0.4f);
}

//
// The car
//
TEST(physics, car_drives)
{
    Stage stage("car", plain(mConcrete, 120.f));
    TestCar car(vec(0.f, 0.6f, -100.f));
    stage.watch(*car.body.shell);
    stage.run(2.f);
    const float stands = car.position().y;
    stage.value("stands_at", stands, 0.03f);
    stage.value("rolls_by_itself", flat_distance(car.position(), vec(0.f, 0.f, -100.f)), 0.1f);
    car.drive(45.f, 250.f);
    stage.run(4.f);
    const float after_4 = car.speed();
    stage.value("speed_after_4", after_4, after_4 * 0.05f);
    stage.run(4.f);
    const float after_8 = car.speed();
    stage.value("speed_after_8", after_8, after_8 * 0.05f);
    const Fvector braked_at = car.position();
    car.brake(800.f);
    float seconds = 0.f;
    for (; seconds < 10.f && car.speed() > 0.1f; seconds += frame_time)
        stage.frame();
    stage.value("stopped_after", seconds, 0.4f);
    stage.value("braking_distance", flat_distance(car.position(), braked_at), 1.5f);
    stage.value("drift", _abs(car.position().x), 0.7f);
    stage.value("lean", car.lean(), 1.5f);
}

// A car drives over a kerb and comes to rest behind it; it is not thrown up.
TEST(physics, car_over_a_kerb)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, 0.f), 60.f, mConcrete);
    ground.box(vec(-5.f, 0.f, -0.25f), vec(5.f, 0.1f, 0.25f), mConcrete);
    Stage stage("car_kerb", ground);
    TestCar car(vec(0.f, 0.6f, -20.f));
    stage.watch(*car.body.shell);
    stage.run(2.f);
    const float stands = car.position().y;
    stage.value("stands_at", stands, 0.03f);
    car.drive(20.f, 250.f);
    float seconds = 0.f, highest = 0.f;
    for (; seconds < 15.f && car.position().z < 5.f; seconds += frame_time)
    {
        stage.frame();
        highest = _max(highest, car.position().y - stands);
    }
    stage.value("over_the_kerb_after", seconds, 0.6f);
    stage.value("thrown_up_by", highest, 0.08f);
    car.brake(800.f);
    stage.run(4.f);
    stage.value("rest_speed", car.speed(), 0.1f);
    stage.value("rests_at", car.position().y, 0.03f);
}

TEST(physics, car_steers)
{
    Stage stage("car_steers", plain(mConcrete, 120.f));
    TestCar car(vec(0.f, 0.6f, -60.f));
    stage.watch(*car.body.shell);
    stage.run(1.f);
    car.drive(20.f, 250.f);
    stage.run(4.f);
    car.steer(20.f);
    // The widest place of a circle is its diameter away.
    const Fvector from = car.position();
    float widest = 0.f;
    for (int i = 0; i < 600; ++i)
    {
        stage.frame();
        widest = _max(widest, flat_distance(car.position(), from));
    }
    stage.value("circle", widest, widest * 0.1f);
    stage.value("speed", car.speed(), 0.4f);
    stage.value("lean", car.lean(), 2.f);
}

// The pedals of a car: off, through the gears, down to where it stands, and back.
TEST(physics, car_goes_by_its_pedals)
{
    Stage stage("car_pedals", plain(mConcrete, 120.f));
    DrivenCar car(vec(0.f, 0.6f, -100.f));
    stage.run(1.f);
    const Fvector parked = car.position();
    CHECK(car.train.start());
    stage.run(2.f);
    CHECK(flat_distance(car.position(), parked) < 0.05f, "it goes by itself, %.2f m", flat_distance(car.position(), parked));

    car.drive(1.f, 0.f);
    float seconds = 0.f;
    for (; seconds < 15.f && car.mover.speed() < 60.f / 3.6f; seconds += frame_time)
        stage.frame();
    CHECK(seconds > 1.f && seconds < 10.f, "60 km/h after %.1f s", seconds);
    CHECK(car.train.gear() >= 2, "gear %u", car.train.gear());
    CHECK_NEAR(car.mover.rolls(), car.mover.speed(), 0.2f * car.mover.speed());
    CHECK(car.train.fuel() < car.def.train->tank);

    const Fvector braked_at = car.position();
    car.drive(0.f, 1.f);
    for (seconds = 0.f; seconds < 10.f && car.mover.speed() > 0.1f; seconds += frame_time)
        stage.frame();
    const float went = flat_distance(car.position(), braked_at);
    CHECK(went > 5.f && went < 40.f, "%.1f m to stand, %.1f s", went, seconds);
    CHECK(_abs(car.position().x) < 0.7f, "%.2f m aside", car.position().x);

    // The pedal stays down: from here on it drives the car back.
    stage.run(3.f);
    CHECK(car.train.gear() == 0 && car.mover.speed() < -1.f, "gear %u, %.1f m/s", car.train.gear(), car.mover.speed());

    // The driver gets out of a car that rolls, and it is held.
    car.mover.let_go();
    stage.run(3.f);
    CHECK(car.speed() < 0.05f && car.train.runs());
}

// An empty car stands on a slope by its hand brake, and rolls down when that is off.
TEST(physics, car_stands_parked)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, -20.f), 20.f, mConcrete);
    ground.slope(vec(0.f, 0.f, 0.f), 10.f, 40.f, 15.f, mConcrete);
    Stage stage("car_parked", ground);
    DrivenCar car(vec(0.f, 20.f * tanf(deg2rad(15.f)) + 1.3f, 20.f));
    stage.run(3.f);
    const Fvector stood = car.position();
    CHECK(stood.z > 15.f, "it slid to %.1f as it was put down", stood.z);
    stage.run(4.f);
    CHECK(car.position().distance_to(stood) < 0.05f, "it slid %.2f m", car.position().distance_to(stood));
    car.mover.park(false);
    stage.run(3.f);
    CHECK(car.position().z < stood.z - 1.f, "it rolled %.2f m", stood.z - car.position().z);
}

// Tracks turn on the spot, and by an arc as they go.
TEST(physics, car_on_tracks)
{
    Stage stage("car_tracks", plain(mConcrete, 60.f));
    DrivenCar car(vec(0.f, 0.6f, 0.f), true);
    stage.run(1.f);
    CHECK(car.train.start());
    const Fvector from = car.position();
    // A push of the pedal lets go of the hand brake.
    car.drive(0.1f, 0.f);
    stage.frame();
    car.drive(0.f, 0.f, 1.f);
    float turned = 0.f, heading = Nav::heading_of(car.mover.ahead());
    for (float seconds = 0.f; seconds < 4.f; seconds += frame_time)
    {
        stage.frame();
        const float now = Nav::heading_of(car.mover.ahead());
        turned -= Nav::turned(heading, now);
        heading = now;
    }
    CHECK(turned > deg2rad(30.f), "it turned %.0f degrees to the right", rad2deg(turned));
    CHECK(flat_distance(car.position(), from) < 2.f, "and went %.1f m", flat_distance(car.position(), from));

    const Fvector ahead = car.mover.ahead(), started = car.position();
    car.drive(1.f, 0.f, -0.5f);
    stage.run(3.f);
    const Fvector went = Fvector().sub(car.position(), started);
    CHECK(went.dotproduct(Fvector().crossproduct(ahead, vec(0.f, 1.f, 0.f))) > 0.5f, "it does not go round to the left");
    CHECK(car.lean() < 10.f);
}

// A vehicle whose configs name all its wheels as steering ones, a BTR, is driven along a road as any other.
TEST(physics, wheels_steer_as_far_as_they_turn)
{
    Stage stage("all_named", plain(mConcrete, 60.f));
    DrivenCar car(vec(0.f, 0.6f, 0.f), false, true);
    stage.run(1.f);
    Fbox form;
    form.set(vec(-0.85f, -0.43f, -1.9f), vec(0.85f, 0.8f, 1.9f));
    const std::optional<Nav::Vehicle> vehicle = car.mover.on_road(form, physics_world()->Gravity());
    CHECK(vehicle.has_value());
    if (!vehicle)
        return;
    CHECK_NEAR(vehicle->base, 2.5f, 0.05f);
    CHECK_NEAR(vehicle->turn, 2.5f / tanf(deg2rad(35.f)), 0.2f);
    car.drive(0.f, 0.f, 1.f);
    stage.run(2.f);
    CHECK_NEAR(car.mover.steered(), 1.f, 0.05f);
}

// Who drives by a line drives a car of wheels along it: straight, round a corner to the left and one to the right.
TEST(physics, car_goes_along_a_line)
{
    Stage stage("car_line", plain(mConcrete, 60.f));
    DrivenCar car(vec(0.f, 0.6f, -40.f));
    stage.run(1.f);
    Fbox form;
    form.set(vec(-0.85f, -0.43f, -1.9f), vec(0.85f, 0.8f, 1.9f));
    const std::optional<Nav::Vehicle> vehicle = car.mover.on_road(form, physics_world()->Gravity());
    CHECK(vehicle.has_value());
    if (!vehicle)
        return;
    CHECK_NEAR(vehicle->base, 2.5f, 0.05f);
    CHECK_NEAR(vehicle->turn, 2.5f / tanf(deg2rad(35.f)), 0.2f);
    CHECK_NEAR(vehicle->behind, 1.9f - 1.25f, 0.05f);
    CHECK_NEAR(car.mover.place().y, 0.f, 0.08f);
    CHECK_NEAR(car.mover.place().z, car.position().z - 1.25f, 0.05f);

    std::vector<Nav::RoadPoint> line;
    line.push_back({.pose = {car.mover.place().x, car.mover.place().z, PI_DIV_2}});
    const auto go_on = [&line](const float curvature, const float length) {
        for (float at = 0.f; at < length; at += 0.5f)
            line.push_back({.pose = Nav::follow(line.back().pose, {curvature, 0.5f}), .curvature = curvature});
    };
    go_on(0.f, 15.f);
    go_on(1.f / 8.f, 8.f * PI_DIV_2);
    go_on(0.f, 10.f);
    go_on(-1.f / 8.f, 8.f * PI_DIV_2);
    go_on(0.f, 10.f);
    Nav::set_speeds(*vehicle, line);

    CHECK(car.train.start());
    u32 point = 0;
    bool is_there = false;
    float seconds = 0.f, aside = 0.f;
    for (; seconds < 60.f && !is_there; seconds += frame_time)
    {
        const Fvector at = car.mover.place();
        Nav::Driving driving = Nav::drive_along(*vehicle, line, point, {at.x, at.z, Nav::heading_of(car.mover.ahead())},
            car.mover.speed(), Nav::curvature_of(*vehicle, car.mover.steered()));
        driving.speed = _min(driving.speed, 8.f);
        car.mover.operate(Nav::pedals(*vehicle, driving, car.mover.speed()));
        is_there = driving.is_there;
        aside = _max(aside, _abs(driving.aside));
        stage.frame();
    }
    const Fvector at = car.mover.place();
    CHECK(is_there, "at the point %u of %zu after %.0f s", point, line.size(), seconds);
    CHECK(aside < 0.8f, "%.2f m off the line", aside);
    CHECK_NEAR(line.back().pose.distance_to({at.x, at.z, 0.f}), 0.f, 0.6f);
}

// The bodies of the wheels show what the wheels do, and what pushes one of them pushes the car.
TEST(physics, wheels_are_carried)
{
    Stage stage("wheels_carried", plain(mConcrete, 60.f));
    TestCar car(vec(0.f, 0.6f, -20.f));
    CPhysicsShell& shell = *car.body.shell;
    CPhysicsElement& wheel = car.body.part("front_left");
    CHECK_NEAR(shell.getMass(), 1300.f, 0.1f);
    stage.run(1.f);
    const auto hub = [&wheel] {
        Fmatrix place;
        wheel.GetGlobalTransformDynamic(&place);
        return place.c;
    };
    CHECK(car.vehicle->has(0) && car.vehicle->state(0).stands);
    CHECK_NEAR(hub().y, 0.33f, 0.02f);

    car.drive(20.f, 250.f);
    stage.run(3.f);
    CPhysicsJoint& joint = *shell.get_JointByStoreOrder(0);
    Fvector turning, axle;
    wheel.get_AngularVel(turning);
    joint.GetAxisDirDynamic(1, axle);
    CHECK_NEAR(turning.magnitude(), car.vehicle->state(0).rate, 0.5f);
    CHECK_NEAR(_abs(turning.dotproduct(axle)), car.vehicle->state(0).rate, 0.5f);
    car.steer(20.f);
    stage.run(1.f);
    CHECK_NEAR(_abs(joint.GetAxisAngle(0)), deg2rad(20.f), 0.02f);

    // A push at a wheel is one at the car.
    car.steer(0.f);
    car.brake(800.f);
    stage.run(5.f);
    CHECK(car.speed() < 0.05f);
    wheel.applyImpulse(vec(0.f, 1.f, 0.f), 1300.f);
    stage.frame();
    CHECK(car.body.velocity().y > 0.2f, "goes up by %.2f", car.body.velocity().y);
    stage.run(3.f);

    // The state of a part tells of its own mass, whatever it carries.
    SPHNetState state;
    car.body.shell->get_ElementSync(0)->get_State(state);
    CHECK_NEAR(flat_distance(state.position, car.place().c), 0.f, 0.01f);
    CHECK_NEAR(state.position.y, car.place().c.y, 0.01f);

    shell.Deactivate();
    CHECK(!shell.vehicle());
}

// A fall tears the wheels off: each lies about by itself, and the car stands on none.
TEST(physics, wheels_come_off)
{
    Stage stage("wheels_torn", plain(mConcrete, 60.f));
    TestCar car(vec(0.f, 10.f, 0.f), 0.f, 20000.f);
    CPhysicsShell& shell = *car.body.shell;
    for (float seconds = 0.f; seconds < 5.f && !shell.isFractured(); seconds += frame_time)
        stage.frame();
    CHECK(shell.isFractured());
    PHSHELL_PAIR_VECTOR parts;
    shell.SplitProcess(parts);
    CHECK(!parts.empty() && parts.size() <= 4, "%u parts", u32(parts.size()));
    CHECK_NEAR(shell.getMass(), 1300.f - 25.f * float(parts.size()), 0.1f);
    u32 left = 0;
    for (u32 i = 0; i < 4; ++i)
        left += car.vehicle->has(i);
    CHECK(left == 4 - parts.size(), "%u wheels left", left);
    for (auto& [part, bone] : parts)
    {
        part->set_PhysicsRefObject(&car.body);
        part->Enable();
    }
    // What was inside of the car is out of it by then.
    stage.run(2.f);
    for (auto& [part, bone] : parts)
        part->applyImpulse(vec(0.f, 1.f, 0.f), 50.f);
    stage.frame();
    for (auto& [part, bone] : parts)
    {
        Fvector velocity;
        part->get_LinearVel(velocity);
        CHECK(velocity.y > 1.f, "goes up at %.2f m/s", velocity.y);
        destroy_physics_shell(part);
    }
}

// A car is solved exactly, and so is what it meets, whichever of the two the world has known longer.
TEST(physics, car_meets_a_box)
{
    for (const bool box_first : {false, true})
    {
        Stage stage(box_first ? "car_meets_older_box" : "car_meets_newer_box", plain(mConcrete, 60.f));
        Body box;
        one_box(box, vec(0.5f, 0.5f, 0.5f), 150.f);
        if (box_first)
            box.build(vec(0.f, 0.5f, 0.f));
        TestCar car(vec(0.f, 0.6f, -20.f));
        if (!box_first)
            box.build(vec(0.f, 0.5f, 0.f));
        stage.watch(*car.body.shell);
        stage.watch(*box.shell);
        stage.run(1.f);
        car.drive(20.f, 250.f);
        stage.run(6.f);
        stage.value("car_speed", car.speed(), 0.3f);
        stage.value("car_went", car.position().z + 20.f, 1.f);
        stage.value("box_pushed", box.position().z, 1.5f);
        stage.value("lean", car.lean(), 2.f);
        car.brake(800.f);
        stage.run(3.f);
        stage.value("rest_speed", car.speed(), 0.1f);
        stage.forget();
    }
}

TEST(physics, car_on_a_ramp)
{
    Ground ground;
    ground.floor(vec(0.f, 0.f, -40.f), 40.f, mConcrete);
    ground.slope(vec(0.f, 0.f, 0.f), 10.f, 30.f, 15.f, mConcrete);
    const float top = 30.f * tanf(deg2rad(15.f));
    ground.quad(vec(-10.f, top, 30.f), vec(-10.f, top, 60.f), vec(10.f, top, 60.f), vec(10.f, top, 30.f), mConcrete);
    ground.floor(vec(0.f, 0.f, 90.f), 30.f, mConcrete);
    Stage stage("car_ramp", ground);
    TestCar car(vec(0.f, 0.6f, -15.f));
    stage.watch(*car.body.shell);
    stage.run(1.f);
    car.drive(30.f, 900.f);
    float seconds = 0.f, most = 0.f;
    for (; seconds < 15.f && car.position().z < 25.f; seconds += frame_time)
    {
        stage.frame();
        most = _max(most, car.lean());
    }
    stage.holds("climbed", car.position().z >= 25.f);
    stage.value("climbed_after", seconds, 0.4f);
    stage.value("leans_most", most, 3.f);
    // Over the edge at the far side, eight metres down.
    for (seconds = 0.f; seconds < 10.f && car.position().y > 2.f; seconds += frame_time)
        stage.frame();
    stage.value("fell_after", seconds, 0.5f);
    car.brake(800.f);
    stage.run(6.f);
    stage.value("rest_speed", car.speed(), 0.3f);
    stage.holds("still_whole", !car.body.shell->isFractured());
}

//
// The player
//
TEST(physics, actor_walks)
{
    for (const float speed : {1.2f, 2.4f, 5.f})
    {
        Stage stage(named("walk", speed).c_str(), plain());
        Walker walker(Walker::actor, vec(0.f, 0.f, -20.f));
        stage.watch(walker);
        for (int i = 0; i < 30; ++i)
        {
            walker.ask({});
            stage.frame();
        }
        stage.holds("on_ground", walker.on_ground());
        float to_speed = 0.f, seconds = 0.f;
        for (; seconds < 2.f; seconds += frame_time)
        {
            walker.ask(vec(0.f, 0.f, speed));
            stage.frame();
            if (!to_speed && flat_speed(walker.velocity()) > speed * 0.9f)
                to_speed = seconds + frame_time;
        }
        const float reached = flat_speed(walker.velocity());
        const Fvector from = walker.position();
        for (int i = 0; i < 60; ++i)
        {
            walker.ask({});
            stage.frame();
        }
        stage.value("speed", reached, reached * 0.02f);
        stage.value("to_speed", to_speed, 0.05f);
        stage.value("stopping_distance", flat_distance(walker.position(), from), 0.05f);
        stage.value("height", walker.position().y, 0.02f);
    }
}

TEST(physics, actor_on_slopes)
{
    for (const float degrees : {10.f, 25.f, 40.f, 55.f})
    {
        Ground ground;
        ground.floor(vec(0.f, 0.f, -10.f), 10.f, mConcrete);
        ground.slope(vec(0.f, 0.f, 0.f), 10.f, 30.f, degrees, mConcrete);
        ground.slope(vec(40.f, 0.f, 0.f), 10.f, 30.f, degrees, mEarthSlide);
        ground.floor(vec(40.f, 0.f, -10.f), 10.f, mConcrete);
        Stage stage(named("actor_slope", degrees).c_str(), ground);
        const float slope = tanf(deg2rad(degrees));
        {
            Walker walker(Walker::actor, vec(0.f, 0.f, -2.f));
            stage.watch(walker);
            for (int i = 0; i < 240; ++i)
            {
                walker.ask(vec(0.f, 0.f, 2.4f));
                stage.frame();
            }
            stage.value("climbed_to", walker.position().z, 0.5f);
            const float up = walker.velocity().magnitude();
            stage.value("speed_up", up, _max(0.05f, up * 0.05f));
            stage.forget();
        }
        // Standing in the middle of it.
        int place = 0;
        for (const pcstr name : {"stands", "stands_slippery"})
        {
            Walker walker(Walker::actor, vec(40.f * float(place++), 10.f * slope + 0.1f, 10.f));
            stage.watch(walker);
            for (int i = 0; i < 180; ++i)
            {
                walker.ask({});
                stage.frame();
            }
            stage.value(name, walker.position().z, _max(0.1f, _abs(10.f - walker.position().z) * 0.1f));
            stage.forget();
        }
        // Across it and down it.
        {
            Walker walker(Walker::actor, vec(-6.f, 15.f * slope + 0.1f, 15.f));
            stage.watch(walker);
            for (int i = 0; i < 120; ++i)
            {
                walker.ask(vec(2.4f, 0.f, 0.f));
                stage.frame();
            }
            stage.value("across_x", walker.position().x, 0.3f);
            stage.value("across_z", walker.position().z, 0.4f);
            for (int i = 0; i < 60; ++i)
            {
                walker.ask(vec(0.f, 0.f, -2.4f));
                stage.frame();
            }
            const float down = walker.velocity().magnitude();
            stage.value("speed_down", down, _max(0.1f, down * 0.05f));
            stage.forget();
        }
    }
}

TEST(physics, actor_on_stairs)
{
    for (const float rise : {0.15f, 0.2f, 0.3f, 0.4f})
    {
        Ground ground = plain();
        ground.stairs(vec(0.f, 0.f, 2.f), 2.f, rise, 0.3f, 15, mConcrete);
        const float top = rise * 15.f, end = 2.f + 0.3f * 15.f;
        ground.quad(vec(-2.f, top, end), vec(-2.f, top, end + 10.f), vec(2.f, top, end + 10.f), vec(2.f, top, end), mConcrete);
        Stage stage(named("stairs", rise).c_str(), ground);
        Walker walker(Walker::actor, vec(0.f, 0.f, 0.f));
        stage.watch(walker);
        float seconds = 0.f;
        for (; seconds < 10.f && walker.position().z < end + 0.5f; seconds += frame_time)
        {
            walker.ask(vec(0.f, 0.f, 2.4f));
            stage.frame();
        }
        stage.holds("climbed", walker.position().z >= end);
        stage.value("height", walker.position().y, 0.25f);
        stage.value("up_after", seconds, _max(0.3f, seconds * 0.1f));
        if (walker.position().z < end)
            continue;
        for (seconds = 0.f; seconds < 10.f && walker.position().z > 0.5f; seconds += frame_time)
        {
            walker.ask(vec(0.f, 0.f, -2.4f));
            stage.frame();
        }
        stage.value("down_after", seconds, 0.4f);
        stage.value("down_height", walker.position().y, 0.05f);
    }
}

// The highest step the player walks onto without a jump.
// Levels lay unseen ramps over their stairs, for the actor alone: the lower edge hangs as high as the first step.
TEST(physics, actor_on_covered_stairs)
{
    constexpr float rise = 0.25f, tread = 0.3f, start = 2.f;
    constexpr int steps = 12;
    constexpr float top = rise * steps, end = start + tread * steps;
    Ground ground = plain();
    ground.stairs(vec(0.f, 0.f, start), 2.f, rise, tread, steps, mConcrete);
    ground.quad(vec(-2.f, top, end), vec(-2.f, top, end + 10.f), vec(2.f, top, end + 10.f), vec(2.f, top, end), mConcrete);
    ground.quad(vec(-2.f, rise + 0.01f, start), vec(-2.f, top, end), vec(2.f, top, end), vec(2.f, rise + 0.01f, start), mFake);
    Stage stage("covered_stairs", ground);
    Walker walker(Walker::actor, vec(0.f, 0.f, 0.f));
    stage.watch(walker);
    float seconds = 0.f;
    for (; seconds < 10.f && walker.position().z < end + 0.5f; seconds += frame_time)
    {
        walker.ask(vec(0.f, 0.f, 2.4f));
        stage.frame();
    }
    stage.holds("climbed", walker.position().z >= end);
    stage.value("height", walker.position().y, 0.05f);
    stage.value("up_after", seconds, 0.4f);
}

TEST(physics, actor_steps_up)
{
    Ground ground = plain();
    constexpr float heights[]{0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.8f};
    for (int i = 0; i < int(std::size(heights)); ++i)
        ground.box(vec(-30.f + 5.f * float(i), 0.f, 2.f), vec(-27.f + 5.f * float(i), heights[i], 8.f), mConcrete);
    Stage stage("steps_up", ground);
    for (int i = 0; i < int(std::size(heights)); ++i)
    {
        Walker walker(Walker::actor, vec(-28.5f + 5.f * float(i), 0.f, 0.f));
        stage.watch(walker);
        for (int k = 0; k < 150; ++k)
        {
            walker.ask(vec(0.f, 0.f, 2.4f));
            stage.frame();
        }
        stage.holds(named("onto", heights[i]).c_str(), walker.position().y > heights[i] - 0.05f);
        stage.forget();
    }
}

// A threshold under a lintel: upright he steps over the one and passes under the other wherever he has the room.
TEST(physics, actor_through_doorways)
{
    struct Doorway
    {
        float threshold, opening; // heights
    };
    constexpr Doorway doorways[]{{0.15f, 2.15f}, {0.05f, 1.9f}, {0.3f, 1.95f}, {0.5f, 2.f}, {0.f, 1.85f}, {0.15f, 1.7f}};
    constexpr float apart = 5.f, half = 0.6f, near_side = 2.f, far_side = 2.2f, wall = 4.f;
    Ground ground = plain();
    for (int i = 0; i < int(std::size(doorways)); ++i)
    {
        const auto [threshold, opening] = doorways[i];
        const float x = apart * float(i), lintel = threshold + opening;
        ground.box(vec(x - 2.f, 0.f, near_side), vec(x - half, wall, far_side), mBricks);
        ground.box(vec(x + half, 0.f, near_side), vec(x + 2.f, wall, far_side), mBricks);
        ground.box(vec(x - half, lintel, near_side - 0.05f), vec(x + half, wall, far_side), mConcrete);
        if (threshold > 0.f)
            ground.box(vec(x - half, 0.f, near_side), vec(x + half, threshold, far_side), mConcrete);
    }
    Stage stage("doorways", ground);
    for (int i = 0; i < int(std::size(doorways)); ++i)
    {
        Walker walker(Walker::actor, vec(apart * float(i), 0.f, 0.f));
        stage.watch(walker);
        for (int k = 0; k < 120; ++k)
        {
            walker.ask(vec(0.f, 0.f, 2.4f));
            stage.frame();
        }
        const std::string name = named("threshold", doorways[i].threshold) + named("_opening", doorways[i].opening);
        stage.holds((name + "_through").c_str(), walker.position().z > far_side + 0.5f);
        stage.value((name + "_height").c_str(), walker.position().y, 0.05f);
        stage.forget();
    }
}

TEST(physics, actor_jumps)
{
    const auto jump = [](const char* scene, const Fvector& run, const Ground& ground) {
        Stage stage(scene, ground);
        Walker walker(Walker::actor, vec(0.f, 0.f, 0.f));
        stage.watch(walker);
        for (int i = 0; i < 60; ++i)
        {
            walker.ask(run);
            stage.frame();
        }
        const Fvector from = walker.position();
        walker.ask(run, true);
        float highest = 0.f, seconds = 0.f, landing = 0.f;
        bool left = false, falls = false;
        for (; seconds < 3.f; seconds += frame_time)
        {
            stage.frame();
            walker.ask(run);
            // The blow on the ceiling is no landing.
            falls = falls || walker.velocity().y < -1.f;
            landing = falls ? _max(landing, walker.contact_speed()) : 0.f;
            highest = _max(highest, walker.position().y);
            left = left || walker.position().y > 0.1f;
            if (left && walker.on_ground() && walker.position().y < 0.05f)
                break;
        }
        stage.value("height", highest, 0.02f);
        stage.value("in_the_air", seconds, 0.05f);
        stage.value("length", flat_distance(walker.position(), from), 0.15f);
        stage.value("landing_speed", landing, _max(0.05f, landing * 0.05f));
    };
    jump("jump_standing", {}, plain());
    jump("jump_walking", vec(0.f, 0.f, 2.4f), plain());
    jump("jump_running", vec(0.f, 0.f, 5.f), plain());
    Ground low = plain();
    low.box(vec(-5.f, 2.1f, -5.f), vec(5.f, 2.5f, 20.f), mConcrete);
    jump("jump_under_a_ceiling", vec(0.f, 0.f, 2.4f), low);
}

// The speeds a landing hurts with: the damage begins at 13 m/s and kills at 30 (actor.ltx).
TEST(physics, actor_falls)
{
    Stage stage("actor_falls", plain());
    for (const float height : {2.f, 4.f, 7.f, 12.f})
    {
        Walker walker(Walker::actor, vec(0.f, height, 0.f));
        stage.watch(walker);
        float hardest = 0.f, seconds = 0.f;
        for (; seconds < 3.f; seconds += frame_time)
        {
            walker.ask({});
            stage.frame();
            hardest = _max(hardest, walker.contact_speed());
        }
        stage.value(named("contact_speed_from", height).c_str(), hardest, hardest * 0.05f);
        stage.value(named("height_from", height).c_str(), walker.position().y, 0.02f);
        stage.forget();
    }
}

TEST(physics, actor_pushes)
{
    for (const float mass : {5.f, 30.f, 120.f, 500.f})
    {
        Stage stage(named("push", mass).c_str(), plain());
        Body box;
        one_box(box, vec(0.4f, 0.4f, 0.4f), mass);
        box.build(vec(0.f, 0.4f, 1.f));
        Walker walker(Walker::actor, vec(0.f, 0.f, -0.5f));
        stage.watch(*box.shell);
        stage.watch(walker);
        for (int i = 0; i < 180; ++i)
        {
            walker.ask(vec(0.f, 0.f, 2.4f));
            stage.frame();
        }
        stage.value("box_moved", box.position().z - 1.f, _max(0.3f, _abs(box.position().z - 1.f) * 0.15f));
        stage.value("actor_moved", walker.position().z + 0.5f, 0.6f);
        stage.value("box_height", box.position().y, 0.05f);
    }
}

TEST(physics, actor_at_walls)
{
    Ground ground = plain();
    ground.box(vec(-20.f, 0.f, 3.f), vec(20.f, 3.f, 4.f), mBricks);
    // A corner and a passage 0.7 m wide.
    ground.box(vec(-21.f, 0.f, -10.f), vec(-20.f, 3.f, 4.f), mBricks);
    ground.box(vec(10.f, 0.f, -10.f), vec(15.f, 3.f, -6.f), mBricks);
    ground.box(vec(15.7f, 0.f, -10.f), vec(20.f, 3.f, -6.f), mBricks);
    Stage stage("walls", ground);
    const auto go = [&](const Fvector& from, const Fvector& velocity, int frames) {
        Walker walker(Walker::actor, from);
        stage.watch(walker);
        for (int i = 0; i < frames; ++i)
        {
            walker.ask(velocity);
            stage.frame();
        }
        stage.forget();
        return std::pair(walker.position(), walker.velocity());
    };
    const auto [along, along_speed] = go(vec(-10.f, 0.f, 1.f), vec(1.7f, 0.f, 1.7f), 180);
    stage.value("along_x", along.x, 0.4f);
    stage.value("along_z", along.z, 0.03f);
    stage.value("along_speed", flat_speed(along_speed), flat_speed(along_speed) * 0.05f);
    const auto [straight, straight_speed] = go(vec(0.f, 0.f, 1.f), vec(0.f, 0.f, 5.f), 120);
    stage.value("straight_z", straight.z, 0.03f);
    stage.value("straight_height", straight.y, 0.03f);
    const auto [corner, corner_speed] = go(vec(-18.f, 0.f, 1.f), vec(-3.5f, 0.f, 3.5f), 180);
    stage.value("corner_x", corner.x, 0.03f);
    stage.value("corner_z", corner.z, 0.03f);
    const auto [through, through_speed] = go(vec(15.35f, 0.f, -12.f), vec(0.f, 0.f, 2.4f), 240);
    stage.value("passage_z", through.z, 0.4f);
}

// The first level's ladder: an upright box of 0.4 m by 3 m at a wall.
class TestLadder final : public IClimableObject
{
public:
    Fvector foot{0.f, 0.f, 0.f};
    float height{3.f};

    float DDAxis(Fvector& dir) const override { return along(dir, vec(0.f, 1.f, 0.f), height * 0.5f); }
    float DDSide(Fvector& dir) const override { return along(dir, vec(1.f, 0.f, 0.f), 0.3f); }
    const Fvector& Norm() const override { return m_norm; }
    float DDNorm(Fvector& dir) const override { return along(dir, vec(0.f, 0.f, -1.f), 0.2f); }
    bool BeforeLadder(CPHCharacter* actor, float tolerance) const override
    {
        return foot.z - at(actor).z > 0.2f + actor->FootRadius() / 2.f + tolerance;
    }
    float DDLowerP(CPHCharacter* actor, Fvector& dir) const override { return to(dir, vec(foot.x, foot.y, foot.z - 0.2f), at(actor)); }
    float DDUpperP(CPHCharacter* actor, Fvector& dir) const override
    {
        return to(dir, vec(foot.x, foot.y + height, foot.z - 0.2f), at(actor));
    }
    float DDToAxis(CPHCharacter* actor, Fvector& dir) const override { return to(dir, vec(foot.x, at(actor).y, foot.z), at(actor)); }
    float AxDistToUpperP(CPHCharacter* actor) const override { return foot.y + height - at(actor).y; }
    float AxDistToLowerP(CPHCharacter* actor) const override { return at(actor).y - foot.y; }
    void DToPlain(CPHCharacter* actor, Fvector& dist) const override { dist.set(0.f, 0.f, foot.z - at(actor).z); }
    float DDToPlain(CPHCharacter* actor, Fvector& dir) const override
    {
        DToPlain(actor, dir);
        return to(dir, dir, vec(0.f, 0.f, 0.f));
    }
    bool InTouch(CPHCharacter* actor) const override
    {
        const Fvector p = at(actor);
        return _abs(foot.z - p.z) < actor->FootRadius() + 0.2f + 0.05f && _abs(p.x - foot.x) < 0.3f && AxDistToLowerP(actor) > -0.3f &&
            AxDistToUpperP(actor) + actor->FootRadius() > -0.3f;
    }
    u16 Material() const override { return mMetal; }

private:
    static Fvector at(CPHCharacter* actor)
    {
        Fvector p;
        actor->GetFootCenter(p);
        return p;
    }
    static float along(Fvector& dir, const Fvector& axis, float length)
    {
        dir = axis;
        return length;
    }
    static float to(Fvector& dir, const Fvector& target, const Fvector& from)
    {
        dir.sub(target, from);
        const float length = dir.magnitude();
        if (length > EPS)
            dir.div(length);
        return length;
    }
    Fvector m_norm{0.f, 0.f, -0.2f};
};

TEST(physics, actor_climbs_a_ladder)
{
    Ground ground = plain();
    ground.box(vec(-3.f, 0.f, 3.f), vec(3.f, 3.f, 9.f), mBricks);
    Stage stage("ladder", ground);
    TestLadder ladder;
    ladder.foot = vec(0.f, 0.f, 2.95f);
    Walker walker(Walker::actor, vec(0.f, 0.f, 1.5f));
    stage.watch(walker);
    float seconds = 0.f, highest = 0.f;
    bool climbed = false;
    for (; seconds < 8.f && walker.position().z < 4.f; seconds += frame_time)
    {
        walker.character->ElevatorState()->SetElevator(&ladder);
        // Looking up the ladder is what climbs it.
        walker.ask(vec(0.f, 1.2f, 1.2f));
        stage.frame();
        climbed = climbed || walker.character->CheckInvironment() == peAtWall;
        highest = _max(highest, walker.position().y);
    }
    stage.holds("climbed", climbed);
    stage.value("highest", highest, 0.2f);
    stage.holds("on_the_roof", walker.position().y > 2.9f);
    stage.value("after", seconds, 0.6f);
}

// He comes to it off its middle, but no farther aside than it is wide, and looks straight at the wall.
TEST(physics, actor_climbs_a_ladder_from_off_its_middle)
{
    Ground ground = plain();
    ground.box(vec(-3.f, 0.f, 3.f), vec(3.f, 3.f, 9.f), mBricks);
    Stage stage("ladder_off_its_middle", ground);
    TestLadder ladder;
    ladder.foot = vec(0.f, 0.f, 2.95f);
    for (const float aside : {-0.25f, -0.15f, 0.15f, 0.25f})
    {
        Walker walker(Walker::actor, vec(aside, 0.f, 1.5f));
        for (float seconds = 0.f; seconds < 3.f && walker.character->CheckInvironment() != peAtWall; seconds += frame_time)
        {
            walker.character->ElevatorState()->SetElevator(&ladder);
            walker.ask(vec(0.f, 1.2f, 1.2f));
            stage.frame();
        }
        CHECK(walker.character->CheckInvironment() == peAtWall);
    }
}

// Put somewhere else he has no ladder, and the next one takes him.
TEST(physics, actor_is_put_off_a_ladder)
{
    Ground ground = plain();
    ground.box(vec(-3.f, 0.f, 3.f), vec(3.f, 3.f, 9.f), mBricks);
    Stage stage("put_off_a_ladder", ground);
    TestLadder ladder;
    ladder.foot = vec(0.f, 0.f, 2.95f);
    Walker walker(Walker::actor, vec(0.f, 0.f, 1.5f));
    const auto climbs = [&] {
        for (float seconds = 0.f; seconds < 3.f && walker.character->CheckInvironment() != peAtWall; seconds += frame_time)
        {
            walker.character->ElevatorState()->SetElevator(&ladder);
            walker.ask(vec(0.f, 1.2f, 1.2f));
            stage.frame();
        }
        return walker.character->CheckInvironment() == peAtWall;
    };
    CHECK(climbs());
    walker.character->SetPosition(vec(0.f, 0.f, -20.f));
    CHECK(!walker.character->ElevatorState()->ClimbingState());
    walker.character->SetPosition(vec(0.f, 0.f, 1.5f));
    CHECK(climbs());
}

// Two hold a box and a man up, and one of them lets go: they fall only after the other has done so as well.
TEST(physics, weight_is_back_once_nobody_bears_it)
{
    Stage stage("borne_by_two", plain());
    const int first{}, second{};
    Body box;
    one_box(box, vec(0.25f, 0.25f, 0.25f), 20.f);
    box.build(vec(0.f, 3.f, 0.f));
    Walker man(Walker::ai, vec(4.f, 3.f, 0.f));
    const auto weigh = [&](bool weighs, const void* by) {
        box.shell->set_ApplyByGravity(weighs, by);
        man.character->SetApplyGravity(weighs, by);
    };
    const auto half_a_second = [&] {
        for (int i = 0; i < 30; ++i)
        {
            man.ask({});
            stage.frame();
        }
    };
    weigh(false, &first);
    weigh(false, &second);
    weigh(true, &first);
    half_a_second();
    CHECK_NEAR(box.position().y, 3.f, 1e-3f);
    CHECK_NEAR(man.position().y, 3.f, 1e-3f);
    CHECK(man.character->ForcedPhysicsControl() && !box.shell->get_ApplyByGravity());
    weigh(true, &second);
    half_a_second();
    CHECK(box.position().y < 2.5f && man.position().y < 2.5f, "%.2f, %.2f", box.position().y, man.position().y);
    CHECK(!man.character->ForcedPhysicsControl() && box.shell->get_ApplyByGravity());
}

// It is the owner who says whether something leads him: the body goes by itself as soon as nothing does.
TEST(physics, who_is_led_goes_nowhere)
{
    struct Owner final : Body
    {
        bool led{true};
        bool ObjectIsLed() const override { return led; }
    };
    Stage stage("led_by_its_owner", plain());
    Owner owner;
    Walker man(Walker::ai, vec(0.f, 0.f, 0.f));
    man.character->SetPhysicsRefObject(&owner);
    const auto half_a_second = [&] {
        for (int i = 0; i < 30; ++i)
        {
            man.ask(vec(0.f, 0.f, 1.5f));
            stage.frame();
        }
    };
    half_a_second();
    CHECK_NEAR(man.position().z, 0.f, 1e-3f);
    owner.led = false;
    half_a_second();
    CHECK(man.position().z > 0.3f, "%.2f", man.position().z);
}

// The end of a ladder under the sill of an opening he does not fit into upright: he is asked to get lower and gets in.
TEST(physics, actor_gets_over_a_ladder)
{
    Ground ground = plain();
    ground.box(vec(-3.f, 0.f, 3.f), vec(3.f, 3.1f, 3.2f), mBricks);
    ground.box(vec(-3.f, 2.6f, 3.2f), vec(3.f, 2.8f, 9.f), mBricks);
    ground.box(vec(-3.f, 4.7f, 3.f), vec(3.f, 5.f, 9.f), mBricks);
    Stage stage("ladder_over", ground);
    TestLadder ladder;
    ladder.foot = vec(0.f, 0.f, 2.95f);
    Walker walker(Walker::actor, vec(0.f, 0.f, 1.5f));
    walker.character->SetLowHeights({1.5f, 1.2f});
    stage.watch(walker);
    CElevatorState& state = *walker.character->ElevatorState();
    float seconds = 0.f, lowered = 0.f;
    bool low_down = false, at_the_end = false;
    for (; seconds < 10.f && walker.position().z < 4.5f; seconds += frame_time)
    {
        state.SetElevator(&ladder);
        walker.ask(vec(0.f, 1.2f, 1.2f));
        stage.frame();
        const float height = walker.position().y;
        low_down = low_down || (height > 0.3f && height < 1.f && state.LeadsOver());
        at_the_end = at_the_end || (height > 2.f && height < 2.5f && state.LeadsOver());
        if (const float headroom = state.Headroom(); headroom > 0.f && walker.character->Height() > headroom + EPS_L)
        {
            lowered = headroom;
            stage.holds("gets_lower", walker.character->TryBox(vec(0.6f, headroom, 0.6f), 0.1f));
        }
    }
    stage.value("lowered_to", lowered, 0.01f);
    stage.holds("jumps_off_from_below", !low_down);
    stage.holds("is_led_over_at_the_end", at_the_end);
    stage.holds("inside", walker.position().z >= 4.5f);
    stage.value("floor", walker.position().y, 0.05f);
    stage.value("after", seconds, 0.6f);
}

// One that stands in the world is found by who comes near, and holds who climbs it off the wall.
TEST(physics, actor_finds_a_ladder)
{
    Ground ground = plain();
    ground.box(vec(-3.f, 0.f, 3.f), vec(3.f, 3.f, 9.f), mBricks);
    Stage stage("ladder_found", ground);
    TestLadder ladder;
    ladder.foot = vec(0.f, 0.f, 2.8f);
    Fmatrix place;
    place.translate(vec(0.f, 1.5f, 2.8f));
    Fobb box;
    box.xform_set(Fidentity);
    box.m_halfsize = vec(0.3f, 1.5f, 0.2f);
    IPHStaticGeomShell* shell = P_BuildLeaderGeomShell(ladder, place, box);
    {
        Walker walker(Walker::actor, vec(0.f, 0.f, 1.f));
        stage.watch(walker);
        float nearest = 10.f;
        bool climbed = false;
        for (float seconds = 0.f; seconds < 8.f && walker.position().z < 4.f; seconds += frame_time)
        {
            walker.ask(vec(0.f, 1.2f, 1.2f));
            stage.frame();
            climbed = climbed || walker.character->CheckInvironment() == peAtWall;
            if (walker.position().y > 0.5f && walker.position().y < 2.5f)
                nearest = _min(nearest, 2.6f - walker.position().z);
        }
        stage.holds("climbed", climbed);
        stage.value("off_its_front", nearest, 0.05f);
        stage.holds("on_the_roof", walker.position().y > 2.9f);
        stage.forget();
    }
    DestroyStaticGeomShell(shell);
}

//
// What is free to move under a character or on its way
//
static pcstr name_of(Walker::Kind kind) { return kind == Walker::actor ? "actor" : "creature"; }

// Nobody asks it to go anywhere. The seconds until it is at rest, or `limit`.
static float comes_to_rest(Stage& stage, Walker& walker, float limit)
{
    float seconds = 0.f;
    for (; seconds < limit && walker.character->IsEnabled(); seconds += frame_time)
    {
        walker.ask({});
        stage.frame();
    }
    return seconds;
}

// A light box and one that bears him, as a floor: he stands, walks, stops and jumps on it.
TEST(physics, stands_on_a_free_body)
{
    for (const Walker::Kind kind : {Walker::actor, Walker::ai})
    {
        for (const float mass : {30.f, 500.f})
        {
            const std::string scene = named((std::string(name_of(kind)) + "_on_a_box").c_str(), mass);
            Stage stage(scene.c_str(), plain());
            Body box;
            one_box(box, vec(1.5f, 0.25f, 1.5f), mass);
            box.build(vec(0.f, 0.25f, 0.f));
            stage.run(1.f);
            constexpr float top = 0.5f;
            Walker walker(kind, vec(0.f, top, -0.5f));
            stage.watch(*box.shell);
            stage.watch(walker);
            const auto on_top = [&] { return walker.on_ground() && _abs(walker.position().y - top) < 0.03f; };

            const float slept_after = comes_to_rest(stage, walker, 5.f);
            stage.run(0.1f);
            CHECK(slept_after < 5.f && !walker.character->IsEnabled() && !box.shell->isEnabled(),
                "%s: awake after %.1f s", scene.c_str(), slept_after);
            CHECK(on_top() && walker.character->LastMaterialIDX() == mWoodBox, "%s: at %.3f, on %u", scene.c_str(),
                walker.position().y, walker.character->LastMaterialIDX());
            CHECK(flat_distance(walker.position(), vec(0.f, 0.f, -0.5f)) < 0.05f, "%s", scene.c_str());

            bool kept = true;
            for (int i = 0; i < 40; ++i)
            {
                walker.ask(vec(0.f, 0.f, 1.2f));
                stage.frame();
                kept = kept && on_top();
            }
            CHECK(kept, "%s: it lost the box as it walked", scene.c_str());
            const float speed = walker.velocity().z;
            stage.value("walks_at", speed, 0.05f);
            const Fvector from = walker.position();
            comes_to_rest(stage, walker, 5.f);
            CHECK(!walker.character->IsEnabled() && on_top(), "%s: it did not stop", scene.c_str());
            stage.value("stops_in", flat_distance(walker.position(), from), 0.1f);
            stage.value("box_moved", flat_distance(box.position(), {}), 0.1f);

            // A creature takes the velocity of its jump.
            walker.ask(kind == Walker::actor ? Fvector{} : vec(0.f, 5.5f, 0.f), true);
            float highest = 0.f;
            for (int i = 0; i < 60; ++i)
            {
                stage.frame();
                walker.ask({});
                highest = _max(highest, walker.position().y - top);
            }
            CHECK(highest > 0.6f, "%s: it jumped %.2f m", scene.c_str(), highest);
            stage.value("jumped", highest, 0.03f);
            comes_to_rest(stage, walker, 8.f);
            CHECK(!walker.character->IsEnabled() && on_top(), "%s: it did not land", scene.c_str());
        }
    }
}

// It moves by itself all the while, and takes along who stands on it.
TEST(physics, stands_on_a_free_body_that_moves)
{
    for (const Walker::Kind kind : {Walker::actor, Walker::ai})
    {
        for (const float mass : {30.f, 500.f})
        {
            const std::string scene = named((std::string(name_of(kind)) + "_borne_by").c_str(), mass);
            Stage stage(scene.c_str(), plain());
            Body box;
            one_box(box, vec(1.5f, 0.25f, 1.5f), mass, mCarBody); // it slides well
            box.build(vec(0.f, 0.25f, 0.f));
            stage.run(1.f);
            Walker walker(kind, vec(0.f, 0.5f, 0.f));
            stage.watch(*box.shell);
            stage.watch(walker);
            bool kept = true;
            for (int i = 0; i < 180; ++i)
            {
                box.throw_at(vec(0.f, 0.f, 1.f));
                walker.ask({});
                stage.frame();
                kept = kept && walker.on_ground();
            }
            // The ground rubs off within a frame what the frame gives the box, and he goes by what it had: a little faster.
            const float went = box.position().z, off = flat_distance(walker.position(), box.position());
            CHECK(went > 1.6f && off < 0.8f && kept, "%s: it went %.2f m, he is %.2f m off its middle", scene.c_str(),
                went, off);
            stage.value("box_went", went, 0.2f);
            stage.value("off_its_middle", off, 0.1f);
        }
    }
}

// The same blow finds the same body, whether it walks, stands or is led along its path.
TEST(physics, thrown_box_strikes)
{
    enum class Does
    {
        walks,
        stands,
        is_led
    };
    struct Case
    {
        pcstr name;
        Walker::Kind kind;
        Does does;
    };
    float speed = 0.f, pushed = 0.f; // of the one that walks
    for (const Case& one : {Case{"strikes_walking_actor", Walker::actor, Does::walks},
             Case{"strikes_standing_actor", Walker::actor, Does::stands},
             Case{"strikes_walking_creature", Walker::ai, Does::walks},
             Case{"strikes_standing_creature", Walker::ai, Does::stands},
             Case{"strikes_led_creature", Walker::ai, Does::is_led}})
    {
        Stage stage(one.name, plain());
        Walker walker(one.kind, {});
        stage.watch(walker);
        const Fvector way = one.does == Does::stands ? Fvector{} : vec(1.2f, 0.f, 0.f);
        u32 refused = 0;
        const auto goes = [&] {
            if (one.does == Does::is_led)
                refused += !walker.lead(way);
            else
                walker.ask(way);
        };
        for (int i = 0; i < 180; ++i)
        {
            goes();
            stage.frame();
        }
        if (one.does != Does::walks)
            CHECK(!walker.character->IsEnabled(), "%s: it does not rest", one.name);

        constexpr float flies = 0.15f; // s, until it is there
        Body box;
        one_box(box, vec(0.2f, 0.2f, 0.2f), 20.f);
        box.build(Fvector().mad(walker.position(), way, flies).add(vec(0.f, 1.2f, 2.f)));
        stage.watch(*box.shell);
        box.throw_at(vec(0.f, 0.f, -10.f));
        refused = 0;
        u32 blows = 0;
        float hardest = 0.f, fastest = 0.f;
        for (int i = 0; i < 60; ++i)
        {
            goes();
            hardest = _max(hardest, walker.contact_speed());
            blows += walker.contact_speed() > 1.f;
            stage.frame();
            fastest = _max(fastest, -walker.velocity().z);
        }
        CHECK(blows > 0 && blows < 4, "%s: struck %u times", one.name, blows);
        stage.value("contact_speed", hardest, _max(0.05f, hardest * 0.05f));
        stage.value("pushed_at", fastest, _max(0.05f, fastest * 0.1f));
        if (one.does == Does::walks)
        {
            speed = hardest;
            pushed = fastest;
            CHECK(speed > 1.f && pushed > 0.2f, "%s: %.2f m/s, pushed at %.2f", one.name, speed, pushed);
        }
        CHECK_NEAR(hardest, speed, 0.15f * speed, "%s", one.name);
        // One that goes by its own will is held to the speed of its walk; the others keep what the box gave them.
        CHECK(fastest > 0.9f * pushed, "%s: pushed at %.2f, not %.2f", one.name, fastest, pushed);
        // It is led on once it has told of the blow and stands free.
        if (one.does == Does::is_led)
        {
            CHECK(refused > 0 && refused < 60, "refused %u times", refused);
            CHECK(walker.lead(way));
        }
    }
}

//
// Stalkers
//
TEST(physics, stalker_walks_by_places)
{
    Ground ground = plain();
    ground.slope(vec(0.f, 0.f, 5.f), 5.f, 10.f, 20.f, mConcrete);
    ground.box(vec(10.f, 0.f, 3.f), vec(14.f, 2.f, 4.f), mBricks);
    Stage stage("stalker_places", ground);
    {
        Walker walker(Walker::ai, vec(0.f, 0.f, 0.f), 1.7f);
        stage.watch(walker);
        int taken = 0, asked = 0;
        float worst = 0.f;
        for (int i = 0; i < 300; ++i)
        {
            const Fvector was = walker.position();
            const float z = was.z + 1.6f * frame_time;
            const Fvector next = vec(0.f, _max(0.f, (z - 5.f) * tanf(deg2rad(20.f))), z);
            stage.frame();
            ++asked;
            taken += walker.place(next);
            worst = _max(worst, walker.position().distance_to(next));
        }
        stage.value("taken", float(taken) / float(asked), 0.02f);
        stage.value("worst_error", worst, 0.03f);
        stage.value("went_to", walker.position().z, 0.2f);
        stage.forget();
    }
    // The level's own walls are the path's care: a step by places does not ask for them.
    {
        Walker walker(Walker::ai, vec(12.f, 0.f, 1.f), 1.7f);
        stage.watch(walker);
        for (int i = 0; i < 240; ++i)
        {
            stage.frame();
            walker.place(Fvector().add(walker.position(), vec(0.f, 0.f, 1.6f * frame_time)));
        }
        stage.value("through_a_wall_to", walker.position().z, 0.1f);
        stage.forget();
    }
    // A body in the way refuses the place, and the walker stays where it met it.
    {
        Body crate;
        one_box(crate, vec(1.f, 1.f, 1.f), 500.f);
        crate.build(vec(-12.f, 1.f, 4.f));
        stage.run(1.f);
        Walker walker(Walker::ai, vec(-12.f, 0.f, 1.f), 1.7f);
        stage.watch(walker);
        stage.frame();
        stage.holds("leap_refused", !walker.place(vec(-12.f, 0.f, 3.65f)));
        stage.value("leapt_to", walker.position().z, 0.05f);
        stage.forget();
    }
}

TEST(physics, stalker_walks_by_itself)
{
    Stage stage("stalker_walks", plain());
    Walker walker(Walker::ai, vec(0.f, 0.f, 0.f), 1.7f);
    stage.watch(walker);
    for (int i = 0; i < 180; ++i)
    {
        walker.ask(vec(0.f, 0.f, 2.f));
        stage.frame();
    }
    const float speed = flat_speed(walker.velocity());
    stage.value("speed", speed, speed * 0.02f);
    stage.value("went_to", walker.position().z, 0.2f);
}

TEST(physics, actor_meets_a_stalker)
{
    Stage stage("actor_meets_stalker", plain());
    Walker walker(Walker::actor, vec(0.05f, 0.f, -3.f)), stalker(Walker::ai, vec(0.f, 0.f, 0.f), 1.7f);
    stage.watch(walker);
    stage.watch(stalker);
    float nearest = 10.f;
    for (int i = 0; i < 180; ++i)
    {
        walker.ask(vec(0.f, 0.f, 2.4f));
        stage.frame();
        stalker.place(vec(0.f, 0.f, 0.f));
        nearest = _min(nearest, flat_distance(walker.position(), stalker.position()));
    }
    stage.value("nearest", nearest, 0.05f);
    stage.value("stalker_moved", flat_distance(stalker.position(), vec(0.f, 0.f, 0.f)), 0.1f);
    stage.value("actor_z", walker.position().z, 0.4f);
}

// The path leads him over the place of an actor who has come to rest: the distance is kept, and the actor gives way,
// alone or by his share.
TEST(physics, stalker_is_led_to_an_actor)
{
    for (const bool movable : {false, true})
    {
        const pcstr scene = movable ? "stalker_led_gives_way" : "stalker_led_goes_on";
        Stage stage(scene, plain());
        Walker walker(Walker::actor, vec(0.05f, 0.f, 0.f)), stalker(Walker::ai, vec(0.f, 0.f, -3.f), 1.7f);
        stalker.character->SetActorMovable(movable);
        stage.watch(walker);
        stage.watch(stalker);
        comes_to_rest(stage, walker, 5.f);
        CHECK(!walker.character->IsEnabled(), "%s: the actor does not rest", scene);
        float nearest = 10.f;
        for (int i = 0; i < 180; ++i)
        {
            walker.ask({});
            stalker.lead(vec(0.f, 0.f, 1.6f));
            stage.frame();
            nearest = _min(nearest, flat_distance(walker.position(), stalker.position()));
        }
        // The radius of the restrictor and that of his ball make 1.15 m.
        CHECK(nearest > 1.08f, "%s: %.2f m from the actor", scene, nearest);
        CHECK(walker.position().z > 0.5f, "%s: the actor is at %.2f", scene, walker.position().z);
        stage.value("nearest", nearest, 0.03f);
        stage.value("actor_z", walker.position().z, 0.3f);
        stage.value("stalker_z", stalker.position().z, 0.3f);

        // He stops, and both of them come to rest.
        for (int i = 0; i < 180; ++i)
        {
            walker.ask({});
            stalker.lead({});
            stage.frame();
        }
        CHECK(!walker.character->IsEnabled() && !stalker.character->IsEnabled(), "%s: somebody goes on", scene);
        CHECK(flat_distance(walker.position(), stalker.position()) > 1.1f, "%s", scene);
    }
}

//
// What holds on, and what is borne
//
// It is led straight ahead in the plane x = 0, whatever way its ground looks.
static void goes_ahead(Stage& stage, Walker& walker, float speed, float seconds, const std::function<void()>& look = {})
{
    for (float left = seconds; left > 0.f; left -= frame_time)
    {
        walker.ask(Fvector().crossproduct(vec(1.f, 0.f, 0.f), walker.character->Frame().up).mul(speed));
        stage.frame();
        if (look)
            look();
    }
}

TEST(physics, holds_on_to_walls_and_ceilings)
{
    Ground ground = plain();
    ground.box(vec(-5.f, 0.f, 3.f), vec(5.f, 4.f, 4.f), mBricks);
    ground.box(vec(-5.f, 4.f, -8.f), vec(5.f, 4.5f, 4.f), mConcrete);
    Stage stage("clings_to_a_room", ground);
    Walker walker(Walker::ai, vec(0.f, 0.f, 0.f), 1.2f);
    walker.character->SetClinging(true);
    stage.watch(walker);
    const Fvector& up = walker.character->Frame().up;
    float on_the_wall = 0.f, off_the_wall = 0.f;
    goes_ahead(stage, walker, 2.f, 5.f, [&] {
        if (up.z > -0.999f || walker.position().y < 1.f || walker.position().y > 3.f)
            return;
        on_the_wall = walker.velocity().y;
        off_the_wall = _max(off_the_wall, _abs(3.f - walker.position().z));
    });
    stage.value("speed_up_the_wall", on_the_wall, on_the_wall * 0.02f);
    stage.value("off_the_wall", off_the_wall, 0.03f);
    stage.holds("on_the_ceiling", up.y < -0.999f);
    stage.value("height_on_the_ceiling", walker.position().y, 0.03f);
    stage.value("went_to", walker.position().z, 0.4f);
    stage.value("beside_its_way", walker.position().x, 0.05f);
    // It hangs there while it wants nothing, and falls on its feet once it lets go.
    const Fvector hung = walker.position();
    goes_ahead(stage, walker, 0.f, 1.f);
    stage.value("crept", walker.position().distance_to(hung), 0.05f);
    walker.character->SetClinging(false);
    goes_ahead(stage, walker, 0.f, 2.f);
    stage.holds("on_its_feet", up.y > 0.999f && walker.on_ground());
    stage.value("fell_to", walker.position().y, 0.02f);
}

TEST(physics, holds_on_over_edges)
{
    Ground ground = plain();
    ground.box(vec(-5.f, 0.f, 3.f), vec(5.f, 2.f, 6.f), mBricks);
    Stage stage("clings_over_a_block", ground);
    Walker walker(Walker::ai, vec(0.f, 0.f, 0.f), 1.2f);
    walker.character->SetClinging(true);
    stage.watch(walker);
    const Fvector& up = walker.character->Frame().up;
    bool rose = false, over = false, came_down = false;
    goes_ahead(stage, walker, 2.f, 8.f, [&] {
        rose = rose || up.z < -0.999f;
        over = over || (rose && up.y > 0.999f && _abs(walker.position().y - 2.f) < 0.03f);
        came_down = came_down || (over && up.z > 0.999f);
    });
    stage.holds("up_its_side", rose);
    stage.holds("over_its_top", over);
    stage.holds("down_the_other_side", came_down);
    stage.holds("on_the_ground_again", came_down && up.y > 0.999f && walker.on_ground());
    stage.value("height", walker.position().y, 0.02f);
    stage.value("went_to", walker.position().z, 0.6f);
}

namespace
{
// A deck led from step to step, as an animation leads a lift. Its middle is at the top.
class Deck final : public CPHUpdateObject
{
public:
    Deck(const Fvector& half, const Fvector& top)
    {
        m_place.translate(top);
        Fobb box;
        box.xform_set(Fidentity);
        box.m_translate = vec(0.f, -half.y, 0.f);
        box.m_halfsize = half;
        const Solver::Part part{box, mMetal};
        Solver::BodyDesc desc;
        desc.parts = {&part, 1};
        desc.place = m_place;
        desc.motion = Solver::Motion::led;
        desc.owner = &m_contacts;
        m_body = ph_world->Bodies().add(desc);
        Activate();
    }
    ~Deck() override
    {
        Deactivate();
        ph_world->Bodies().remove(m_body);
    }
    // Where on it something is, from the middle of its top.
    Fvector on_it(const Fvector& there) const
    {
        Fvector here;
        Fmatrix().invert(m_place).transform_tiny(here, there);
        return here;
    }

    Fvector velocity{};
    float turn{}; // radians a second

private:
    void PhTune(float step) override
    {
        const Fvector there = Fvector().mad(m_place.c, velocity, step);
        m_yaw += turn * step;
        m_place.rotateY(m_yaw);
        m_place.c = there;
        ph_world->Bodies().lead(m_body, m_place);
    }
    void PhDataUpdate(float) override {}

    SPHContactOwner m_contacts;
    Solver::BodyId m_body;
    Fmatrix m_place;
    float m_yaw{};
};
} // namespace

// What stands on a thing that moves goes with it, and goes its own way on it.
TEST(physics, rides_a_platform)
{
    struct Ride
    {
        pcstr name;
        Fvector velocity;
        float turn;
    };
    for (const Ride& ride : {Ride{"lift", vec(0.f, 1.5f, 0.f), 0.f}, Ride{"carriage", vec(3.f, 0.f, 0.f), 0.f},
             Ride{"carousel", vec(0.f, 0.f, 0.f), 0.5f}})
    {
        for (const Walker::Kind kind : {Walker::actor, Walker::ai})
        {
            const std::string scene = std::string("ride_") + ride.name + (kind == Walker::actor ? "_actor" : "_creature");
            Stage stage(scene.c_str(), plain());
            Deck deck(vec(4.f, 0.2f, 4.f), vec(0.f, 0.5f, 0.f));
            Walker walker(kind, vec(1.5f, 0.5f, 0.f));
            stage.watch(walker);
            const auto stands = [&](float seconds) {
                for (float left = seconds; left > 0.f; left -= frame_time)
                {
                    walker.ask({});
                    stage.frame();
                }
            };
            stands(0.5f);
            deck.velocity = ride.velocity;
            deck.turn = ride.turn;
            stands(2.f);
            const Fvector rode = deck.on_it(walker.position());
            stage.value("left_behind", flat_distance(rode, vec(1.5f, 0.f, 0.f)), 0.1f);
            stage.value("height_on_it", rode.y, 0.03f);
            stage.value("turned_with_it", walker.character->SupportTurn(), 0.02f);
            // A second of a walk along it.
            goes_ahead(stage, walker, 1.5f, 1.f);
            stage.value("walked_on_it", flat_distance(deck.on_it(walker.position()), rode), 0.15f);
            // It stops, and so does who stands on it.
            deck.velocity = {};
            deck.turn = 0.f;
            stands(0.5f);
            const Fvector rests = walker.position();
            stands(0.5f);
            stage.value("went_on", walker.position().distance_to(rests), 0.02f);
            stage.value("height_after", deck.on_it(walker.position()).y, 0.02f);
            stage.holds("on_ground", walker.on_ground());
            stage.forget();
        }
    }
}

//
// Placement
//
TEST(physics, actor_crouches_and_stands)
{
    Ground ground = plain();
    for (int i = 0; i < 3; ++i)
    {
        static constexpr float ceilings[]{1.3f, 1.65f, 1.95f};
        ground.box(vec(6.f * float(i) + 3.f, ceilings[i], -3.f), vec(6.f * float(i) + 8.f, ceilings[i] + 0.3f, 3.f), mConcrete);
    }
    Stage stage("crouch", ground);
    for (int i = 0; i < 4; ++i)
    {
        static constexpr pcstr names[]{"open", "under_1.3", "under_1.65", "under_1.95"};
        Walker walker(Walker::actor, vec(6.f * float(i) - 0.5f, 0.f, 0.f), 1.2f);
        stage.watch(walker);
        for (int k = 0; k < 30; ++k)
        {
            walker.ask({});
            stage.frame();
        }
        // The boxes of the player (actor.ltx): from the lowest one to the middle one, then to the highest.
        const auto rises = [&walker](float height) {
            CPHCharacter& body = *walker.character;
            const Fvector box = vec(0.6f, height, 0.6f);
            const float was = body.Height();
            const bool room = body.HasRoomFor(box, 0.01f);
            CHECK(body.Height() == was); // it only tells
            const bool rose = body.TryBox(box, 0.01f);
            CHECK(rose == room);
            return rose;
        };
        const std::string name = names[i];
        stage.holds((name + "_crouched").c_str(), rises(1.5f));
        stage.holds((name + "_standing").c_str(), rises(1.8f));
        for (int k = 0; k < 30; ++k)
        {
            walker.ask({});
            stage.frame();
        }
        stage.value((name + "_height").c_str(), walker.position().y, 0.05f);
        stage.value((name + "_moved").c_str(), flat_distance(walker.position(), vec(6.f * float(i) - 0.5f, 0.f, 0.f)), 0.1f);
        stage.forget();
    }
}

// A body asked to stand where it does not fit is moved to where it does.
TEST(physics, placement_in_tight_places)
{
    Ground ground = plain();
    ground.box(vec(1.f, 0.f, -3.f), vec(1.5f, 3.f, 3.f), mBricks);
    ground.box(vec(-1.5f, 0.f, 0.6f), vec(1.f, 3.f, 1.f), mBricks);
    Stage stage("placement", ground);
    {
        Body man;
        one_man(man);
        man.skeleton.bind();
        struct Case
        {
            pcstr name;
            Fvector at;
        };
        for (const Case& c : {Case{"open", vec(-5.f, 0.f, -5.f)}, Case{"wall", vec(0.85f, 0.f, -2.f)}, Case{"corner", vec(0.85f, 0.f, 0.45f)},
                 Case{"sunk", vec(-5.f, -0.4f, -5.f)}})
        {
            Fmatrix at;
            at.translate(c.at);
            man.xform = at;
            const Fvector middle = Fvector().add(c.at, vec(0.f, 0.9f, 0.f));
            Fvector out = middle;
            const std::string name = c.name;
            const bool fits = ActivateShapeCharacterPhysicsSupport(man, vec(0.6f, 1.8f, 0.6f), middle, at, false, true, out);
            stage.holds((name + "_fits").c_str(), fits);
            stage.value((name + "_moved_flat").c_str(), flat_distance(out, middle), 0.05f);
            stage.value((name + "_moved_up").c_str(), out.y - middle.y, 0.05f);
            stage.trace(&out, sizeof(out));
        }
    }
    {
        Body crate;
        one_box(crate, vec(0.3f, 0.3f, 0.3f), 30.f);
        crate.skeleton.bind();
        for (const auto& [name, at] : {std::pair{"crate_wall", vec(0.9f, 0.3f, -2.f)}, std::pair{"crate_sunk", vec(-5.f, 0.05f, 5.f)}})
        {
            crate.xform.translate(at);
            Fvector center = at, out = at;
            ActivateShapePhysShellHolder(crate, crate.xform, vec(0.6f, 0.6f, 0.6f), center, out);
            stage.value((std::string(name) + "_x").c_str(), out.x, 0.05f);
            stage.value((std::string(name) + "_y").c_str(), out.y, 0.05f);
            stage.trace(&out, sizeof(out));
        }
    }
    {
        Body charge;
        one_box(charge, vec(0.1f, 0.1f, 0.1f), 1.f);
        charge.skeleton.bind();
        const Fvector at = vec(0.95f, 0.05f, -2.f);
        charge.xform.translate(at);
        Fvector place = at;
        ActivateShapeExplosive(charge, vec(0.4f, 0.4f, 0.4f), place);
        stage.value("explosive_x", place.x, 0.05f);
        stage.value("explosive_y", place.y, 0.05f);
        stage.trace(&place, sizeof(place));
    }
}

//
// Holding
//
static void carries(pcstr scene, bool breakable)
{
    Stage stage(scene, plain());
    Body box;
    one_box(box, vec(0.25f, breakable ? 0.23f : 0.25f, 0.25f), breakable ? 20.f : 25.f);
    if (breakable)
    {
        CBoneData& lid = box.skeleton.add("lid", 0, vec(0.f, 0.23f, 0.f), 5.f, mWoodBox);
        Skeleton::box(lid, vec(0.25f, 0.02f, 0.25f), vec(0.f, 0.02f, 0.f));
        lid.IK_data.ik_flags.set(SJointIKData::flBreakable, true);
        lid.IK_data.break_force = 5500.f;
        lid.IK_data.break_torque = 10000.f;
    }
    box.build(vec(0.f, 0.25f, 1.f));
    Walker walker(Walker::actor, vec(0.f, 0.f, 0.f));
    // The section of the actor's own model.
    Skeleton::box(walker.body.skeleton.add("hand", -1, vec(0.f, 1.1f, 0.5f), 1.f, mActor), vec(0.05f, 0.05f, 0.05f));
    walker.body.skeleton.bind();
    walker.body.skeleton.user_data("[capture]\r\nbone = hand\r\npull_distance = 2.0\r\ndistance = 0.7\r\ncapture_force = 2500\r\n"
                                   "time_limit = 100000\r\npull_force = 2500\r\nvelocity_scale = 0.1\r\n");
    stage.watch(*box.shell);
    stage.watch(walker);
    for (int i = 0; i < 30; ++i)
    {
        walker.ask({});
        stage.frame();
    }
    walker.body.capture = phcapture_create(walker.character, &box, nullptr);
    stage.holds("taken", !walker.body.capture->Failed());
    for (int i = 0; i < 120; ++i)
    {
        walker.ask({});
        stage.frame();
    }
    stage.value("held_height", box.position().y, 0.1f);
    stage.value("held_distance", flat_distance(box.position(), walker.position()), 0.15f);
    for (int i = 0; i < 180; ++i)
    {
        walker.ask(vec(0.f, 0.f, -1.5f));
        stage.frame();
    }
    stage.holds("still_held", !walker.body.capture->Failed());
    stage.value("carried_to", box.position().z, 0.4f);
    stage.value("actor_at", walker.position().z, 0.4f);
    if (breakable)
    {
        // What is pulled harder than the hands hold comes out of them.
        for (int i = 0; i < 30 && !walker.body.capture->Failed(); ++i)
        {
            box.shell->applyForce(0.f, 0.f, 12000.f);
            walker.ask({});
            stage.frame();
        }
        stage.holds("torn_out", walker.body.capture->Failed());
        return;
    }
    phcapture_destroy(walker.body.capture);
    for (int i = 0; i < 120; ++i)
    {
        walker.ask({});
        stage.frame();
    }
    stage.value("let_go_height", box.position().y, 0.05f);
}

TEST(physics, capture) { carries("capture", false); }

// A thing that breaks is held by the same hands with the same strength.
TEST(physics, capture_of_a_breakable_thing) { carries("capture_breakable", true); }

// A frame of the game that takes long brings the world as far as short ones do.
TEST(physics, long_frames)
{
    for (const float dt : {1.f / 240.f, 1.f / 60.f, 1.f / 15.f})
    {
        Stage stage(named("frame", 1.f / dt).c_str(), plain());
        Body box;
        one_box(box, vec(0.25f, 0.25f, 0.25f), 20.f);
        box.build(vec(0.f, 5.f, 0.f));
        Walker walker(Walker::actor, vec(3.f, 0.f, 0.f));
        stage.watch(*box.shell);
        stage.watch(walker);
        for (float seconds = 0.f; seconds < 0.6f; seconds += dt)
        {
            walker.ask(vec(0.f, 0.f, 2.4f));
            stage.frame(dt);
        }
        stage.value("fell", 5.f - box.position().y, 0.15f);
        stage.value("walked", walker.position().z, 0.1f);
    }
}
