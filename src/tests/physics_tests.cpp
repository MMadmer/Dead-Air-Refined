// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scenes the physics is held to (physics_stage.h): what a body, a ragdoll, a door, a car and a character do, in numbers.
// A speed is held to 2 %, the height of a jump to 2 cm, a place where something comes to rest to what the eye tells apart.
#include "physics_stage.h"

#include "xrPhysics/BlockAllocator.h"
#include "xrPhysics/IActivationShape.h"
#include "xrPhysics/IClimableObject.h"
#include "xrPhysics/IPHCapture.h"
#include "xrPhysics/MovementBoxDynamicActivate.h"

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

// A car of 1200 kg: the body and four sprung wheels of 25 kg, the front ones steer. The engine and the brakes work through the
// joints of the wheels, as CCar does.
struct TestCar
{
    explicit TestCar(const Fvector& at, float yaw_degrees = 0.f)
    {
        CBoneData& root = body.skeleton.add("body", -1, vec(0.f, 0.f, 0.f), 1200.f, mCarBody);
        Skeleton::box(root, vec(0.8f, 0.45f, 1.9f), vec(0.f, 0.35f, 0.f));
        root.center_of_mass = vec(0.f, 0.f, 0.f);
        for (const float z : {1.25f, -1.25f})
        {
            for (const float x : {-0.75f, 0.75f})
            {
                static constexpr pcstr names[]{"front_left", "front_right", "back_left", "back_right"};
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
            }
        }
        body.build(at, false, yaw_degrees);
        for (u16 i = 1; i <= 4; ++i)
            body.shell->get_ElementByStoreOrder(i)->SetAirResistance(0.f, 0.f);
        body.shell->SetPrefereExactIntegration();
        body.shell->set_DynamicScales(1.f, 1.f);
        body.shell->set_DynamicLimits(default_l_limit, default_w_limit * 100.f);
        steer(0.f);
        drive(0.f, 0.f);
    }

    CPhysicsJoint& joint(int wheel) { return *body.shell->get_JointByStoreOrder(u16(wheel)); }
    // The speed of the wheels' turning (rad/s) and the torque of each.
    void drive(float speed, float torque)
    {
        body.shell->Enable();
        for (int i = 0; i < 4; ++i)
        {
            joint(i).SetVelocity(-speed, 1);
            joint(i).SetForce(torque, 1);
        }
    }
    void steer(float degrees)
    {
        for (int i = 0; i < 2; ++i)
        {
            joint(i).SetHiLimitDynamic(0, deg2rad(degrees));
            joint(i).SetLoLimitDynamic(0, deg2rad(degrees));
        }
    }
    Fvector position() const { return body.position(); }
    float speed() const { return body.velocity().magnitude(); }
    // How far the car leans from upright, in degrees.
    float lean()
    {
        Fmatrix place;
        body.part("body").GetGlobalTransformDynamic(&place);
        return rad2deg(acosf(clampr(place.j.y, -1.f, 1.f)));
    }

    Body body;
};
} // namespace

// What a step records of its contacts stays apart, however many there are, in every step anew.
TEST(physics, records_of_a_step_stay_apart)
{
    CBlockAllocator<u32, 4> records;
    for (int step = 0; step < 3; ++step)
    {
        xr_vector<u32*> taken;
        for (u32 i = 0; i < 11; ++i)
        {
            taken.push_back(records.add());
            *taken.back() = i;
        }
        for (u32 i = 0; i < taken.size(); ++i)
            CHECK(*taken[i] == i, "record %u of step %d", i, step);
        records.empty();
    }
}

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
    box.shell->TransformPosition(aside, mh_clear);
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
    grenade.shell->SetAllGeomTraced();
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
        bolt.shell->set_DynamicLimits(200.f, default_w_limit);
        bolt.shell->SetAirResistance(0.f, 0.f);
        bolt.shell->SetAllGeomTraced();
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
    strike(8.f);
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

    {
        Body light, heavy;
        one_box(light, vec(0.2f, 0.2f, 0.2f), 1.f);
        one_box(heavy, vec(0.2f, 0.2f, 0.2f), 500.f);
        light.build(vec(2.f, 0.2f, 0.f));
        heavy.build(vec(0.f, 0.2f, 0.f));
        heavy.shell->change_contact_rules([](SPHContactRules& rules) { rules.others_stand = true; });
        heavy.throw_at(vec(8.f, 0.f, 0.f));
        stage.run(2.f);
        stage.holds("stopped_by_what_it_does_not_push",
            _abs(light.position().x - 2.f) < 0.02f && heavy.position().x < 1.65f);
    }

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
    stage.holds("energy_of_the_fall", met.energy > 70.f && met.energy < 95.f);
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
    body.shell->SetPrefereExactIntegration();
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
    body.shell->SetPrefereExactIntegration();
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
        body.shell->SetPrefereExactIntegration();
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
    body.shell->SetPrefereExactIntegration();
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
    body.shell->SetPrefereExactIntegration();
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
            gate.shell->SetPrefereExactIntegration();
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
    car.drive(0.f, 800.f);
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
    car.drive(0.f, 800.f);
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
        car.drive(0.f, 800.f);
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
    car.drive(0.f, 800.f);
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
        float highest = 0.f, seconds = 0.f;
        bool left = false;
        for (; seconds < 3.f; seconds += frame_time)
        {
            stage.frame();
            walker.ask(run);
            highest = _max(highest, walker.position().y);
            left = left || walker.position().y > 0.1f;
            if (left && walker.on_ground() && walker.position().y < 0.05f)
                break;
        }
        stage.value("height", highest, 0.02f);
        stage.value("in_the_air", seconds, 0.05f);
        stage.value("length", flat_distance(walker.position(), from), 0.15f);
        stage.value("landing_speed", walker.contact_speed(), _max(0.05f, walker.contact_speed() * 0.05f));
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
    IPhysicsShellHolder* cast_IPhysicsShellHolder() override { return &m_holder; }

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
    Body m_holder;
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
        walker.character->SetElevator(&ladder);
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

//
// Placement
//
namespace
{
// The boxes of the player: standing, crouched, crouched low (actor.ltx).
class TestMovement final : public IPHMovementControl
{
public:
    explicit TestMovement(Walker& walker) : m_walker(walker)
    {
        int i = 0;
        for (const float height : {1.8f, 1.5f, 1.2f})
            m_boxes[i++].set(-0.3f, 0.f, -0.3f, 0.3f, height, 0.3f);
        m_box = m_boxes[0];
    }
    // The box `id` where the character is: false, and the present one kept, where it does not fit.
    bool take(u32 id)
    {
        const Fbox was = m_box;
        const bool fits = ActivateBoxDynamic(this, true, id, 9, 5, 0.01f);
        if (fits)
            InterpolateBox(id, 1.f);
        else
            set(was);
        return fits;
    }

    CPHCharacter* character() override { return m_walker.character; }
    void actor_calculate(Fvector& accel, const Fvector& dir, float, float, float, bool) override
    {
        character()->SetCamDir(dir);
        character()->SetMaximumVelocity(accel.magnitude() / 10.f);
        character()->SetAcceleration(accel);
        character()->Reinit();
    }
    const Fbox* Boxes() override { return m_boxes; }
    const Fbox& Box() override { return m_box; }
    void InterpolateBox(u32 id, float k) override
    {
        Fbox box;
        box.vMin.lerp(m_box.vMin, m_boxes[id].vMin, k);
        box.vMax.lerp(m_box.vMax, m_boxes[id].vMax, k);
        set(box);
    }

private:
    void set(const Fbox& box)
    {
        m_box = box;
        const Fvector size = {box.x2 - box.x1, box.y2 - box.y1, box.z2 - box.z1};
        character()->SetBox(size);
    }
    Walker& m_walker;
    Fbox m_boxes[3], m_box;
};
} // namespace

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
        TestMovement movement(walker);
        // From the lowest box: the middle one, then the highest.
        movement.InterpolateBox(2, 1.f);
        const std::string name = names[i];
        stage.holds((name + "_crouched").c_str(), movement.take(1));
        stage.holds((name + "_standing").c_str(), movement.take(0));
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
            const bool fits = ActivateShapeCharacterPhysicsSupport(out, vec(0.6f, 1.8f, 0.6f), middle, at, false, true, &man);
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
            ActivateShapePhysShellHolder(&crate, crate.xform, vec(0.6f, 0.6f, 0.6f), center, out);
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
        Fvector size, place = at;
        ActivateShapeExplosive(&charge, vec(0.4f, 0.4f, 0.4f), size, place);
        stage.value("explosive_x", place.x, 0.05f);
        stage.value("explosive_y", place.y, 0.05f);
        stage.value("explosive_size", size.magnitude(), 0.05f);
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
