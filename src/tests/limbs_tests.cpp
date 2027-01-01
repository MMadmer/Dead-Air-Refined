// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The legs of anything, without a game: two bones that reach a place, a foot on a slope, a step, a wall and a ceiling, and
// the way of a foot between the motion and the ground, a stride that fits the way of its body.
#include "xrCore/xrCore.h"

#include "xrCore/Animation/Limbs.h"

#include "check.h"

#include <algorithm>
#include <iterator>

namespace
{
constexpr float degree = PI / 180.f;
// Of a man: how long his leg is, and how slow a foot is that is put down.
constexpr float mans_leg = 0.9f, slow_foot = 0.6f;

struct Leg
{
    limbs::Joints joints;
    limbs::Shape shape;
    float upper, lower;
};

Fvector unit(tests::Random& random)
{
    for (;;)
    {
        const Fvector v{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)};
        if (const float length = v.magnitude(); length > 0.2f && length < 1.f)
            return Fvector().mul(v, 1.f / length);
    }
}

Fmatrix any_turn(tests::Random& random) { return Fmatrix().rotation(unit(random), random(-PI, PI)); }

Fmatrix at(const Fmatrix& turn, const Fvector& place)
{
    Fmatrix m = turn;
    m.c = place;
    return m;
}

// A leg in any space: bent by so much about its hinge, with bones whose own axes lie anyhow.
Leg leg(tests::Random& random, const float upper, const float lower, const float bend, const float most_bent = 130.f * degree)
{
    const Fmatrix space = at(any_turn(random), {random(-3.f, 3.f), random(-3.f, 3.f), random(-3.f, 3.f)});
    const auto pose = [&](const float bent)
    {
        limbs::Joints joints;
        joints.hip = space;
        joints.knee = Fmatrix().rotation({1.f, 0.f, 0.f}, bent);
        joints.knee.c = {0.f, -upper, 0.f};
        joints.ankle = Fidentity;
        joints.ankle.c = {0.f, -lower, 0.f};
        joints.knee.mulA_43(joints.hip);
        joints.ankle.mulA_43(joints.knee);
        return joints;
    };
    const limbs::Joints bind = pose(20.f * degree);
    return {pose(bend), limbs::shape_of(bind, most_bent - 20.f * degree), upper, lower};
}

float knee_of(const limbs::Joints& joints)
{
    const Fvector a = Fvector().sub(joints.knee.c, joints.hip.c), b = Fvector().sub(joints.ankle.c, joints.knee.c);
    return atan2f(Fvector().crossproduct(a, b).magnitude(), a.dotproduct(b));
}

float turned(const Fmatrix& a, const Fmatrix& b)
{
    return std::max({a.i.distance_to(b.i), a.j.distance_to(b.j), a.k.distance_to(b.k)});
}

// Somewhere the leg can go to: so far from the hip, no more than this aside from where it is.
Fmatrix goal_of(tests::Random& random, const Leg& leg, const float distance, const float aside)
{
    Fvector way = Fvector().sub(leg.joints.ankle.c, leg.joints.hip.c).normalize();
    const Fvector axis = Fvector().crossproduct(way, unit(random)).normalize();
    Fmatrix().rotation(axis, random(-aside, aside)).transform_dir(way);
    return at(any_turn(random), Fvector().mad(leg.joints.hip.c, way, distance));
}

limbs::Contact ground(const Fvector& point, const Fvector& normal) { return {.point = point, .normal = normal, .touched = true}; }

limbs::Footing footing(const Fmatrix& ankle)
{
    limbs::Footing foot{.ankle = ankle};
    ankle.transform_tiny(foot.toe, {0.f, -0.1f, 0.18f});
    ankle.transform_tiny(foot.heel, {0.f, -0.1f, -0.06f});
    ankle.transform_tiny(foot.side, {0.05f, -0.1f, 0.06f});
    return foot;
}

float lowest(const limbs::Footing& motion, const Fmatrix& ankle, const limbs::Contact& contact)
{
    const Fmatrix by = Fmatrix().mul_43(ankle, Fmatrix().invert(motion.ankle));
    float height = FLT_MAX;
    for (Fvector point : {motion.toe, motion.heel, motion.side})
    {
        by.transform_tiny(point);
        height = std::min(height, Fvector().sub(point, contact.point).dotproduct(contact.normal));
    }
    return height;
}

// Two legs on flat ground, by the way of their feet alone: a step takes 1.1 seconds and six tenths of it the foot is down
// and goes back under the body as fast as the motion does; through the air it comes to its place with the same speed.
namespace walk
{
constexpr float speed = 1.3f, step = 1.1f, down = 0.66f;

struct At
{
    float way, height;
    bool stands;
};
At foot(float time)
{
    time -= step * floorf(time / step);
    constexpr float reach = 0.5f * speed * down, air = step - down;
    if (time < down)
        return {reach - speed * time, 0.f, true};
    const float t = (time - down) / air, t2 = t * t, t3 = t2 * t;
    const float way = reach * (2.f * (3.f * t2 - 2.f * t3) - 1.f) - speed * air * (2.f * t3 - 3.f * t2 + t);
    return {way, 0.12f * _sqr(sinf(PI * t)), false};
}
} // namespace walk
} // namespace

TEST(limbs, a_leg_reaches_what_it_can)
{
    tests::Random random;
    float worst = 0.f, worst_bone = 0.f, worst_knee = 0.f, worst_turn = 0.f;
    for (int i = 0; i < 20000; ++i)
    {
        Leg one = leg(random, random(0.1f, 0.6f), random(0.1f, 0.6f), random(5.f, 110.f) * degree);
        const float whole = one.upper + one.lower;
        const float shortest = limbs::reach_of(one.shape, one.joints.hip.c.distance_to(one.joints.ankle.c)).shortest;
        const Fmatrix goal = goal_of(random, one, random(shortest, 0.96f * whole), PI);
        const float left = limbs::reach(one.joints, one.shape, goal);
        worst = std::max({worst, left, one.joints.ankle.c.distance_to(goal.c)});
        worst_turn = std::max(worst_turn, turned(one.joints.ankle, goal));
        worst_bone = std::max({worst_bone, _abs(one.joints.hip.c.distance_to(one.joints.knee.c) - one.upper),
            _abs(one.joints.knee.c.distance_to(one.joints.ankle.c) - one.lower)});
        worst_knee = std::max(worst_knee, knee_of(one.joints) - one.shape.most_bent);
    }
    CHECK(worst < 0.001f, "the ankle is left %g m away", worst);
    CHECK(worst_bone < 1e-4f, "a bone grows by %g m", worst_bone);
    CHECK(worst_knee < 0.01f, "the knee passes its stop by %g", worst_knee);
    CHECK_NEAR(worst_turn, 0.f, 0.f);
}

TEST(limbs, what_is_too_far_and_too_near)
{
    tests::Random random;
    for (int i = 0; i < 2000; ++i)
    {
        Leg one = leg(random, 0.4f, 0.47f, random(5.f, 100.f) * degree);
        Leg other = one;
        limbs::reach(one.joints, one.shape, goal_of(random, one, random(1.f, 3.f), 1.f));
        const float stretched = one.joints.hip.c.distance_to(one.joints.ankle.c);
        CHECK(stretched > 0.96f * 0.87f && stretched <= 0.87f + 1e-4f, "%g m", stretched);

        const float shortest = limbs::reach_of(other.shape, other.joints.hip.c.distance_to(other.joints.ankle.c)).shortest;
        limbs::reach(other.joints, other.shape, goal_of(random, other, random(0.f, 0.1f), 1.f));
        CHECK_NEAR(other.joints.hip.c.distance_to(other.joints.ankle.c), shortest, 1e-3f);
    }
    // A bone without length, as some skeletons have, is left alone.
    Leg flat = leg(random, 0.f, 0.3f, 0.5f);
    const limbs::Joints before = flat.joints;
    limbs::reach(flat.joints, flat.shape, Fidentity);
    CHECK(flat.joints.ankle.c.distance_to(before.ankle.c) == 0.f && turned(flat.joints.hip, before.hip) == 0.f);
}

TEST(limbs, the_pose_of_the_motion_is_kept)
{
    tests::Random random;
    float worst = 0.f;
    for (int i = 0; i < 5000; ++i)
    {
        // Straight, over the straight and bent.
        Leg one = leg(random, random(0.2f, 0.6f), random(0.2f, 0.6f), random(-4.f, 120.f) * degree);
        const limbs::Joints before = one.joints;
        limbs::reach(one.joints, one.shape, before.ankle);
        worst = std::max({worst, one.joints.knee.c.distance_to(before.knee.c), one.joints.ankle.c.distance_to(before.ankle.c),
            turned(one.joints.hip, before.hip), turned(one.joints.knee, before.knee)});
    }
    CHECK(worst < 2e-3f, "a pose that is there already moves by %g", worst);
}

TEST(limbs, a_knee_bends_where_the_motion_bends_it)
{
    tests::Random random;
    for (int i = 0; i < 2000; ++i)
    {
        Leg one = leg(random, 0.4f, 0.47f, random(10.f, 90.f) * degree);
        const Fvector plane = Fvector().crossproduct(Fvector().sub(one.joints.knee.c, one.joints.hip.c),
            Fvector().sub(one.joints.ankle.c, one.joints.knee.c)).normalize();
        const Fvector way = Fvector().sub(one.joints.ankle.c, one.joints.hip.c).normalize();
        // Along its own line the leg only folds.
        limbs::reach(one.joints, one.shape, at(Fidentity, Fvector().mad(one.joints.hip.c, way, random(0.45f, 0.83f))));
        CHECK(_abs(Fvector().sub(one.joints.knee.c, one.joints.hip.c).normalize().dotproduct(plane)) < 2e-3f);
        CHECK(Fvector().crossproduct(Fvector().sub(one.joints.knee.c, one.joints.hip.c),
            Fvector().sub(one.joints.ankle.c, one.joints.knee.c)).dotproduct(plane) > 0.f);
    }
}

TEST(limbs, a_small_step_of_the_goal_is_a_small_one_of_the_leg)
{
    tests::Random random;
    float worst = 0.f;
    for (int i = 0; i < 300; ++i)
    {
        const Leg one = leg(random, 0.4f, 0.47f, random(10.f, 90.f) * degree);
        const Fvector from = goal_of(random, one, random(0.45f, 0.82f), 0.8f).c;
        const Fvector to = goal_of(random, one, random(0.45f, 0.82f), 0.8f).c;
        const int steps = 1 + int(from.distance_to(to) / 0.001f);
        Fvector knee{};
        for (int step = 0; step <= steps; ++step)
        {
            limbs::Joints joints = one.joints;
            const Fvector goal = Fvector().lerp(from, to, float(step) / float(steps));
            if (goal.distance_to(joints.hip.c) < 0.4f)
                break;
            limbs::reach(joints, one.shape, at(Fidentity, goal));
            if (step)
                worst = std::max(worst, joints.knee.c.distance_to(knee));
            knee = joints.knee.c;
        }
    }
    CHECK(worst < 0.005f, "the knee leaps %g m for a millimetre", worst);
}

TEST(limbs, a_foot_lies_on_any_ground)
{
    tests::Random random;
    for (int i = 0; i < 3000; ++i)
    {
        // A floor, a slope, a wall or a ceiling: the body stands along up, the ground leans up to the limit of the foot.
        const Fvector up = unit(random);
        const Fvector lean = Fvector().crossproduct(up, unit(random)).normalize();
        Fvector normal = up;
        Fmatrix().rotation(lean, random(0.f, 29.f) * degree).transform_dir(normal);
        Fmatrix body = any_turn(random);
        body.mulA_43(Fmatrix().rotation(Fvector().crossproduct(body.j, up).normalize(),
            atan2f(Fvector().crossproduct(body.j, up).magnitude(), body.j.dotproduct(up))));
        const limbs::Footing foot = footing(at(body, {random(-5.f, 5.f), random(-5.f, 5.f), random(-5.f, 5.f)}));
        const limbs::Contact contact = ground(Fvector().mad(foot.heel, up, random(-0.3f, 0.3f)), normal);

        const Fmatrix stands = limbs::lay(foot, contact, up, limbs::Lay::Stand);
        CHECK_NEAR(lowest(foot, stands, contact), 0.f, 1e-3f);
        CHECK(stands.j.distance_to(normal) < 1e-3f, "the sole does not lie flat");

        const Fmatrix clear = limbs::lay(foot, contact, up, limbs::Lay::Clear);
        const float height = lowest(foot, foot.ankle, contact);
        CHECK(turned(clear, foot.ankle) == 0.f);
        CHECK_NEAR(lowest(foot, clear, contact), std::max(0.f, height), 1e-3f);
        if (height >= 0.f)
            CHECK(clear.c.distance_to(foot.ankle.c) == 0.f);
    }
    // Flat ground under the sole changes nothing.
    const limbs::Footing foot = footing(at(Fidentity, {1.f, 0.1f, 2.f}));
    const Fvector up{0.f, 1.f, 0.f};
    const Fmatrix same = limbs::lay(foot, ground({}, up), up, limbs::Lay::Stand);
    CHECK(same.c.distance_to(foot.ankle.c) < 1e-6f && turned(same, foot.ankle) == 0.f);
    // Nor does no ground at all.
    CHECK(limbs::lay(foot, {}, up, limbs::Lay::Stand).c.distance_to(foot.ankle.c) == 0.f);
}

TEST(limbs, a_sole_takes_the_plane_or_the_step)
{
    tests::Random random;
    const limbs::Contact none;
    for (int i = 0; i < 1000; ++i)
    {
        const Fvector up = unit(random);
        Fvector ahead = Fvector().crossproduct(up, unit(random)).normalize();
        const Fvector aside = Fvector().crossproduct(up, ahead);
        const auto under = [&](const float z, const float x, const float height, const Fvector& normal) {
            return ground(Fvector().mul(ahead, z).mad(aside, x).mad(up, height), normal);
        };
        // A slope is one plane, whatever the three say of it.
        Fvector lean = up;
        Fmatrix().rotation(ahead, random(-40.f, 40.f) * degree).transform_dir(lean);
        const auto over = [&](const float z, const float x) {
            const Fvector flat = Fvector().mul(ahead, z).mad(aside, x);
            return -flat.dotproduct(lean) / up.dotproduct(lean);
        };
        const limbs::Contact slope = limbs::under_sole(under(0.2f, 0.f, over(0.2f, 0.f), lean),
            under(-0.1f, 0.f, over(-0.1f, 0.f), lean), under(0.05f, 0.1f, over(0.05f, 0.1f), lean), up);
        CHECK(slope.touched && slope.normal.distance_to(lean) < 1e-3f, "%g off the slope", slope.normal.distance_to(lean));

        // A foot over the edge of a step stands flat on the upper one, and leans over a low edge.
        const float step = random(0.1f, 0.4f);
        const limbs::Contact stair =
            limbs::under_sole(under(0.2f, 0.f, step, up), under(-0.1f, 0.f, 0.f, up), under(0.05f, 0.1f, 0.f, up), up);
        CHECK(stair.normal.distance_to(up) < 1e-5f);
        CHECK_NEAR(stair.point.dotproduct(up), step, 1e-5f);
        const limbs::Contact curb =
            limbs::under_sole(under(0.2f, 0.f, 0.03f, up), under(-0.1f, 0.f, 0.f, up), under(0.05f, 0.1f, 0.015f, up), up);
        CHECK_NEAR(curb.normal.dotproduct(ahead), -0.1f, 0.01f);

        // Over the brink of a roof it stands on what there is.
        const limbs::Contact brink = limbs::under_sole(none, under(-0.1f, 0.f, 0.f, up), none, up);
        CHECK(brink.touched && brink.normal.distance_to(up) < 1e-6f);
    }
    CHECK(!limbs::under_sole(none, none, none, {0.f, 1.f, 0.f}).touched);
}

TEST(limbs, a_toe_bends_out_of_a_step)
{
    Fmatrix toe = at(Fidentity, {0.f, 0.05f, 0.f});
    limbs::clear_toe(toe, {0.f, 0.f, 0.08f}, ground({0.f, 0.08f, 0.f}, {0.f, 1.f, 0.f}));
    Fvector tip;
    toe.transform_tiny(tip, {0.f, 0.f, 0.08f});
    CHECK_NEAR(tip.y, 0.08f, 1e-4f);
    CHECK_NEAR(tip.x, 0.f, 1e-5f);
    CHECK(tip.z > 0.f);
    Fmatrix free = at(Fidentity, {0.f, 0.05f, 0.f});
    limbs::clear_toe(free, {0.f, 0.f, 0.08f}, ground({}, {0.f, 1.f, 0.f}));
    CHECK(turned(free, Fidentity) == 0.f);
}

TEST(limbs, a_planted_foot_stands)
{
    const Fvector up{0.f, 1.f, 0.f};
    limbs::Foot foot;
    limbs::Contact floor = ground({}, up);
    floor.ground = 7;
    constexpr float frame = 1.f / 60.f;
    const auto show = [&](const Fvector& ankle, const bool step) {
        return foot.place(
            {.motion = footing(at(Fidentity, ankle)), .contact = floor, .up = up, .leg = mans_leg, .step = step,
                .slow = slow_foot, .passed = frame});
    };
    // The motion swings the foot, puts it down and slides it back a little: it stays where it came down.
    Fmatrix shown = show({0.f, 0.3f, 0.f}, false);
    CHECK_NEAR(shown.c.y, 0.3f, 1e-6f);
    float leap = 0.f;
    Fvector before = shown.c;
    for (int i = 1; i <= 20; ++i)
    {
        shown = show({0.f, 0.3f - 0.01f * float(i), 0.f}, false);
        leap = std::max(leap, shown.c.distance_to(before));
        before = shown.c;
    }
    const Fvector down = before;
    for (int i = 0; i < 24; ++i)
    {
        shown = show({0.f, 0.1f, -0.01f * float(i)}, true);
        CHECK(shown.c.distance_to(down) < 1e-4f, "it slides");
        leap = std::max(leap, shown.c.distance_to(before));
        before = shown.c;
    }
    CHECK(foot.holds() && foot.stands());
    // The ground carries it.
    floor.ground_place.c = {0.f, 0.f, 0.05f};
    shown = show({0.f, 0.1f, -0.23f}, true);
    CHECK_NEAR(shown.c.z, down.z + 0.05f, 1e-4f);
    before = shown.c;
    // It is lifted, and comes to the motion within a third of a second without a leap.
    for (int i = 0; i < 20; ++i)
    {
        shown = show({0.f, 0.2f, -0.23f}, false);
        leap = std::max(leap, shown.c.distance_to(before));
        before = shown.c;
    }
    CHECK(!foot.stands());
    CHECK(shown.c.distance_to({0.f, 0.2f, -0.23f}) < 0.002f);
    CHECK(leap < 0.05f, "the foot leaps %g m in a frame", leap);
    // A body put elsewhere takes its feet with it at once.
    shown = show({40.f, 0.1f, 0.f}, true);
    CHECK(shown.c.distance_to({40.f, 0.1f, 0.f}) < 1e-4f);
}

// Whatever the motion says, a foot in the air is not drawn to the ground, and one that flies over it is not stopped.
TEST(limbs, a_foot_is_put_down_near_the_ground_and_slow)
{
    const Fvector up{0.f, 1.f, 0.f};
    const limbs::Contact floor = ground({}, up);
    limbs::Foot high;
    for (int i = 0; i < 30; ++i)
    {
        const Fmatrix shown = high.place({.motion = footing(at(Fidentity, {0.f, 0.3f, 0.f})), .contact = floor, .up = up,
            .lift = 0.2f, .leg = mans_leg, .step = true, .slow = slow_foot, .passed = 0.016f});
        CHECK(shown.c.distance_to({0.f, 0.3f, 0.f}) < 1e-5f && !high.stands());
    }
    limbs::Foot fast;
    for (int i = 0; i < 30; ++i)
    {
        const Fvector ankle{0.f, 0.1f, 0.05f * float(i)};
        const Fmatrix shown = fast.place(
            {.motion = footing(at(Fidentity, ankle)), .contact = floor, .up = up, .leg = mans_leg, .step = i > 2,
                .slow = slow_foot, .passed = 0.016f});
        CHECK(shown.c.distance_to(ankle) < 1e-4f && !fast.holds());
    }
    CHECK(fast.stands());
    // Faster than the body can drag it, it swings.
    limbs::Foot swift;
    for (int i = 0; i < 30; ++i)
        swift.place({.motion = footing(at(Fidentity, {0.f, 0.1f, 0.05f * float(i)})), .contact = floor, .up = up,
            .leg = mans_leg, .step = true, .slow = 0.5f, .swift = 2.f, .passed = 0.016f});
    CHECK(!swift.stands());
    // It is held as soon as it is slow.
    const Fvector last{0.f, 0.1f, 1.45f};
    for (int i = 0; i < 10; ++i)
        fast.place({.motion = footing(at(Fidentity, last)), .contact = floor, .up = up, .leg = mans_leg, .step = true,
            .slow = slow_foot, .passed = 0.016f});
    CHECK(fast.holds());
}

TEST(limbs, a_foot_rolls_from_the_heel_to_the_toe)
{
    const Fvector up{0.f, 1.f, 0.f};
    limbs::Foot foot;
    const limbs::Contact floor = ground({}, up);
    Fvector stood{};
    // The heel strikes with the toe up, the foot comes flat and rises on its toe, while the motion drags and turns it.
    for (int i = 0; i <= 40; ++i)
    {
        const float pitch = (i < 10 ? -20.f + 2.f * float(i) : i < 25 ? 0.f : 2.f * float(i - 25)) * degree;
        const Fmatrix lean = Fmatrix().rotation({1.f, 0.f, 0.f}, pitch);
        Fmatrix ankle = Fmatrix().mul_43(Fmatrix().rotation(up, 0.004f * float(i)), lean);
        ankle.c = {0.f, 0.2f, 0.002f * float(i)};
        const limbs::Footing motion = footing(ankle);
        const Fmatrix shown =
            foot.place({.motion = motion, .contact = floor, .up = up, .leg = mans_leg, .step = true, .slow = slow_foot,
                .passed = 0.015f});
        CHECK_NEAR(lowest(motion, shown, floor), 0.f, 1e-3f);
        CHECK(turned(shown, lean) < 2e-3f, "it turns by %g with the motion", turned(shown, lean));
        Fvector toe;
        shown.transform_tiny(toe, {0.f, -0.1f, 0.18f});
        if (!i)
            stood = toe;
        CHECK_NEAR(toe.x, stood.x, 1e-3f);
        CHECK_NEAR(toe.z, stood.z, 1e-3f);
    }
}

TEST(limbs, a_stand_too_far_away_is_left_by_a_step)
{
    const Fvector up{0.f, 1.f, 0.f};
    limbs::Foot foot;
    const limbs::Contact floor = ground({}, up);
    float farthest = 0.f, highest = 0.f, fastest = 0.f;
    Fvector before{0.f, 0.1f, 0.f};
    const auto show = [&](const float way, const bool rests)
    {
        const Fvector ankle{0.f, 0.1f, way};
        const Fmatrix shown = foot.place({.motion = footing(at(Fidentity, ankle)), .contact = floor, .up = up,
            .leg = mans_leg, .step = true, .rests = rests, .slow = slow_foot, .passed = 0.01f});
        farthest = std::max(farthest, shown.c.distance_to(ankle));
        highest = std::max(highest, shown.c.y - 0.1f);
        fastest = std::max(fastest, shown.c.distance_to(before));
        before = shown.c;
    };
    for (int i = 0; i <= 100; ++i)
        show(0.005f * float(i), false);
    CHECK(farthest < 0.32f, "it is dragged by %g m", farthest);
    CHECK(highest > 0.03f, "it slides instead of a step: %g m", highest);
    CHECK(fastest < 0.05f, "it leaps by %g m", fastest);
    // One that stands aside of a body at rest comes to it when its time is over.
    for (int i = 0; i < 200; ++i)
        show(0.5f, true);
    CHECK_NEAR(before.z, 0.5f, 0.04f);
}

// The feet of a stride are where the body goes: whatever way that is, one that stands does not slide.
TEST(limbs, a_stride_meets_the_speed_and_the_way_of_the_body)
{
    tests::Random random;
    for (int i = 0; i < 3000; ++i)
    {
        const Fvector up = unit(random), ahead = Fvector().crossproduct(up, unit(random)).normalize();
        const Fvector motion = Fvector().mul(ahead, random(0.5f, 5.f));
        const float angle = random(-49.f, 49.f) * degree, share = random(0.61f, 1.34f);
        Fvector body;
        Fmatrix().rotation(up, angle).transform_dir(body, Fvector().mul(motion, share));
        if (body.magnitude() < 0.31f)
            continue;
        const limbs::Stride stride = limbs::stride_of(motion, body, up, 50.f * degree);
        CHECK_NEAR(stride.turn, angle, 1e-3f);
        CHECK_NEAR(stride.stretch, share, 2e-3f);

        // For a thousandth of a second the foot goes back under the hip by its motion.
        const Fvector hip{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)};
        const Fvector ankle = Fvector().mad(hip, up, -0.8f).mad(ahead, random(-0.4f, 0.4f)).mad(unit(random), 0.1f);
        const Fvector from = limbs::stepped(stride, hip, ankle, up);
        const Fvector to = limbs::stepped(stride, hip, Fvector().mad(ankle, motion, -0.1f), up);
        CHECK(Fvector().sub(from, to).distance_to(Fvector().mul(body, 0.1f)) < 2e-3f);
        CHECK_NEAR(Fvector().sub(from, ankle).dotproduct(up), 0.f, 1e-4f);

        // A hip that has made a part of the turn with its leg leaves the rest to it.
        const float part = 0.5f * stride.turn;
        Fvector carried = ankle;
        limbs::turn_about(hip, up, part).transform_tiny(carried);
        CHECK(limbs::stepped(stride, hip, carried, up, part).distance_to(from) < 1e-3f);
    }

    const Fvector up{0.f, 1.f, 0.f}, motion{0.f, 0.f, 1.4f};
    // The way aside is followed as far as the hips turn, and along what they turned to as fast as it goes there.
    const limbs::Stride aside = limbs::stride_of(motion, {1.4f, 0.f, 0.f}, up, 50.f * degree);
    CHECK_NEAR(aside.turn, 50.f * degree, 1e-3f);
    CHECK_NEAR(aside.stretch, cosf(40.f * degree), 1e-3f);
    // Neither who stands, nor who is pushed against his steps, nor a motion that goes nowhere is fitted.
    for (const limbs::Stride& none :
        {limbs::stride_of(motion, {}, up, 1.f), limbs::stride_of(motion, {0.f, 0.f, -1.f}, up, 1.f),
            limbs::stride_of({0.f, 0.f, 0.1f}, motion, up, 1.f)})
    {
        CHECK_NEAR(none.turn, 0.f, 0.f);
        CHECK_NEAR(none.stretch, 1.f, 1e-6f);
    }
    // More than a leg can do is left to the foot.
    CHECK_NEAR(limbs::stride_of(motion, {0.f, 0.f, 9.f}, up, 1.f).stretch, 1.35f, 1e-5f);
    CHECK_NEAR(limbs::stride_of(motion, {0.f, 0.f, 0.5f}, up, 1.f).stretch, 0.6f, 1e-5f);
    // Another way is taken smoothly.
    limbs::Stride smooth = aside;
    float before = smooth.turn;
    for (int i = 0; i < 60; ++i)
    {
        smooth.follow(limbs::stride_of({1.4f, 0.f, 0.f}, {1.4f, 0.f, 0.f}, up, 1.f), 1.f / 60.f);
        CHECK(before - smooth.turn < 9.f * degree && smooth.turn <= before);
        before = smooth.turn;
    }
    CHECK_NEAR(smooth.turn, 0.f, 0.001f);
    CHECK_NEAR(smooth.stretch, 1.f, 0.001f);
    CHECK_NEAR(_abs(smooth.way.x), 1.f, 0.001f);
}

TEST(limbs, a_walk_of_any_speed_does_not_slide)
{
    const Fvector up{0.f, 1.f, 0.f}, motion{0.f, 0.f, walk::speed};
    const limbs::Contact floor = ground({}, up);
    for (const float rate : {30.f, 60.f, 144.f})
        for (const float share : {0.6f, 0.7f, 0.85f, 1.f, 1.2f, 1.35f})
            for (const float way : {0.f, 40.f * degree, -25.f * degree})
            {
                Fvector body;
                Fmatrix().rotation(up, way).transform_dir(body, Fvector().mul(motion, share));
                const limbs::Stride stride = limbs::stride_of(motion, body, up, 50.f * degree);
                limbs::Foot feet[2];
                Fvector stood[2];
                bool stands[2]{};
                float worst = 0.f;
                int down = 0, held = 0;
                for (int i = 0; i < int(5.f * rate); ++i)
                {
                    const float time = float(i) / rate;
                    for (int n = 0; n < 2; ++n)
                    {
                        const float moment = time + 0.5f * walk::step * float(n);
                        const walk::At is = walk::foot(moment);
                        const Fvector hip{n ? 0.1f : -0.1f, 0.9f, 0.f};
                        Fvector ankle = limbs::stepped(stride, hip, {hip.x, 0.1f + is.height, is.way}, up);
                        ankle.mad(body, time);
                        const limbs::Footing foot = footing(at(Fidentity, ankle));
                        const Fmatrix shown = feet[n].place({.motion = foot, .contact = floor, .up = up, .lift = is.height,
                            .leg = mans_leg, .step = is.stands, .stays = is.stands && walk::foot(moment + 0.25f).stands,
                            .slow = 0.5f + 0.2f * body.magnitude(), .passed = 1.f / rate});
                        if (time < walk::step)
                            continue;
                        down += is.stands ? 1 : 0;
                        held += feet[n].holds() ? 1 : 0;
                        if (feet[n].stands())
                        {
                            const Fvector toe = foot.at(shown).toe;
                            if (!stands[n])
                                stood[n] = toe;
                            worst = std::max(worst, toe.distance_to(stood[n]));
                        }
                        stands[n] = feet[n].stands();
                    }
                }
                CHECK(worst < 0.01f, "at %g of the speed a foot slides %g m", share, worst);
                CHECK(float(held) > 0.95f * float(down), "a foot is held for %d frames of %d", held, down);
            }
}

TEST(limbs, a_turn_on_the_spot_steps)
{
    const Fvector up{0.f, 1.f, 0.f};
    const limbs::Contact floor = ground({}, up);
    constexpr float frame = 1.f / 60.f;
    for (const float speed : {45.f * degree, 90.f * degree, -180.f * degree})
    {
        limbs::Foot feet[2];
        int steps[2]{};
        bool stepped[2]{};
        float twisted = 0.f;
        Fmatrix shown[2]{};
        limbs::Footing motion[2]{};
        for (int i = 0; i < 240; ++i)
        {
            // Two seconds it turns, and two it stands.
            const Fmatrix body = Fmatrix().rotation(up, speed * frame * float(std::min(i, 120)));
            const bool all_stand = feet[0].stands() && feet[1].stands();
            const int next = feet[1].strain() > feet[0].strain() ? 1 : 0;
            for (int n = 0; n < 2; ++n)
            {
                motion[n] = footing(Fmatrix().mul_43(body, at(Fidentity, {n ? 0.1f : -0.1f, 0.1f, -0.05f})));
                shown[n] = feet[n].place({.motion = motion[n], .contact = floor, .up = up, .leg = mans_leg,
                    .step = true, .rests = true, .may_step = all_stand && next == n, .may_leave = !feet[1 - n].steps(),
                    .slow = slow_foot, .passed = frame});
                steps[n] += feet[n].steps() && !stepped[n] ? 1 : 0;
                stepped[n] = feet[n].steps();
                if (feet[n].holds())
                    twisted = std::max(twisted, acosf(std::clamp(shown[n].k.dotproduct(motion[n].ankle.k), -1.f, 1.f)));
            }
            CHECK(!(feet[0].steps() && feet[1].steps()), "both feet are in the air");
        }
        CHECK(steps[0] >= 2 && steps[1] >= 2, "%d and %d steps", steps[0], steps[1]);
        CHECK(twisted < 41.f * degree, "the body turns %g degrees over its foot", twisted / degree);
        for (int n = 0; n < 2; ++n)
        {
            CHECK(feet[n].holds());
            CHECK(shown[n].c.distance_to(motion[n].ankle.c) < 0.07f);
            CHECK(shown[n].k.dotproduct(motion[n].ankle.k) > cosf(9.f * degree));
        }
    }
}

// In a fight a body turns at a whole round a second with its feet apart: they come after it one by one and are not dragged.
TEST(limbs, a_quick_turn_steps_too)
{
    const Fvector up{0.f, 1.f, 0.f};
    const limbs::Contact floor = ground({}, up);
    for (const float rate : {30.f, 60.f, 144.f})
        for (const float round : {110.f * degree, -170.f * degree})
        {
            limbs::Foot feet[2];
            Fvector stood[2]{};
            bool stands[2]{}, airborne = false;
            float dragged = 0.f;
            limbs::Footing motion[2]{};
            Fmatrix shown[2]{};
            for (int i = 0; i < int(3.f * rate); ++i)
            {
                const float turned = std::min(PI_MUL_2 * float(i) / rate, _abs(round));
                const Fmatrix body = Fmatrix().rotation(up, round < 0.f ? -turned : turned);
                const bool all_stand = feet[0].stands() && feet[1].stands();
                const int next = feet[1].strain() > feet[0].strain() ? 1 : 0;
                for (int n = 0; n < 2; ++n)
                {
                    motion[n] = footing(Fmatrix().mul_43(body, at(Fidentity, {n ? 0.25f : -0.25f, 0.1f, -0.05f})));
                    shown[n] = feet[n].place({.motion = motion[n], .contact = floor, .up = up, .leg = mans_leg,
                        .step = true, .rests = true, .may_step = all_stand && next == n,
                        .may_leave = !feet[1 - n].steps(), .slow = slow_foot, .passed = 1.f / rate});
                    // On its ball a foot may turn, so it is the toe that stays.
                    const Fvector toe = motion[n].at(shown[n]).toe;
                    if (feet[n].stands() && stands[n])
                        dragged = std::max(dragged, toe.distance_to(stood[n]));
                    else if (feet[n].stands())
                        stood[n] = toe;
                    stands[n] = feet[n].stands();
                }
                airborne = airborne || (feet[0].steps() && feet[1].steps());
            }
            CHECK(!airborne, "both feet are in the air");
            CHECK(dragged < 0.02f, "a foot is dragged by %g m", dragged);
            for (int n = 0; n < 2; ++n)
                CHECK(feet[n].holds() && shown[n].c.distance_to(motion[n].ankle.c) < 0.07f);
        }
}

// A body stops in the middle of a step: the foot comes to where it will stand through the air and not along the ground.
TEST(limbs, a_foot_of_a_body_that_stops_does_not_slide)
{
    const Fvector up{0.f, 1.f, 0.f};
    const limbs::Contact floor = ground({}, up);
    limbs::Foot foot;
    Fvector stood{};
    bool stands = false;
    float slid = 0.f, highest = 0.f;
    Fmatrix shown{};
    for (int i = 0; i < 90; ++i)
    {
        const float way = 0.3f * std::min(float(i) / 12.f, 1.f);
        const limbs::Footing motion = footing(at(Fidentity, {0.f, 0.1f, way}));
        shown = foot.place({.motion = motion, .contact = floor, .up = up, .leg = mans_leg, .step = i > 2, .rests = i > 2,
            .slow = slow_foot, .passed = 1.f / 60.f});
        const Fvector toe = motion.at(shown).toe;
        if (foot.stands() && stands)
            slid = std::max(slid, toe.distance_to(stood));
        else if (foot.stands())
            stood = toe;
        stands = foot.stands();
        highest = std::max(highest, shown.c.y - 0.1f);
    }
    CHECK(slid < 0.01f, "it slides %g m", slid);
    CHECK(highest > 0.02f, "it does not leave the ground: %g m", highest);
    CHECK(foot.holds() && shown.c.distance_to({0.f, 0.1f, 0.3f}) < 0.07f);
}

// On a platform that goes the feet do as on ground that stands: one that is left aside comes to its motion.
TEST(limbs, a_foot_steps_on_ground_that_goes)
{
    const Fvector up{0.f, 1.f, 0.f};
    for (const float speed : {0.f, 1.5f, 8.f})
    {
        limbs::Contact floor = ground({}, up);
        floor.ground = 7;
        limbs::Foot foot;
        Fvector lies{};
        for (int i = 0; i < 180; ++i)
        {
            floor.ground_place.c.x = speed * float(i) / 60.f;
            const float aside = i < 30 ? 0.f : 0.2f;
            const Fvector ankle{floor.ground_place.c.x, 0.1f, aside};
            const Fmatrix shown = foot.place({.motion = footing(at(Fidentity, ankle)), .contact = floor, .up = up,
                .leg = mans_leg, .step = true, .rests = true, .slow = slow_foot, .passed = 1.f / 60.f});
            lies.sub(shown.c, ankle);
        }
        CHECK(foot.holds() && lies.magnitude() < 0.05f, "at %g m/s it is left %g m aside", speed, lies.magnitude());
    }
}

// Ground that is another one at every place does not keep a step in the air.
TEST(limbs, a_step_ends_on_any_ground)
{
    const Fvector up{0.f, 1.f, 0.f};
    limbs::Foot foot;
    int stepped = 0, longest = 0;
    for (int i = 0; i < 120; ++i)
    {
        const limbs::Contact floor = ground({0.f, i % 2 ? 0.02f : 0.f, 0.f}, up);
        const Fvector ankle{0.f, 0.1f, 0.02f * float(std::min(i, 60))};
        foot.place({.motion = footing(at(Fidentity, ankle)), .contact = floor, .up = up, .leg = mans_leg,
            .step = true, .rests = true, .slow = slow_foot, .passed = 1.f / 60.f});
        stepped = foot.steps() ? stepped + 1 : 0;
        longest = std::max(longest, stepped);
    }
    CHECK(longest > 3 && longest < 28, "a step of %d frames", longest);
}

TEST(limbs, a_body_goes_down_for_its_lowest_foot)
{
    const Fvector up{0.f, 1.f, 0.f}, hip{0.f, 0.84f, 0.f};
    const limbs::Shape leg{.most_bent = 130.f * degree, .upper = 0.44f, .lower = 0.46f};
    const auto foot = [&](const float height, const float aside = 0.f) {
        return limbs::stance_of(hip, {}, {aside, height, 0.f}, up, leg, 0.84f, 0.24f);
    };
    CHECK_NEAR(limbs::body_offset({}), 0.f, 0.f);
    {
        const limbs::Stance flat[] = {foot(0.f), foot(0.f)};
        CHECK_NEAR(limbs::body_offset(flat), 0.f, 1e-6f);
    }
    // One foot lower: the body goes down for it all but what the leg can be longer.
    {
        const limbs::Stance step[] = {foot(0.f), foot(-0.2f)};
        CHECK_NEAR(limbs::body_offset(step), -0.177f, 1e-3f);
        const limbs::Stance alone[] = {foot(-0.2f)};
        CHECK_NEAR(limbs::body_offset(alone), -0.2f, 1e-5f);
    }
    {
        const limbs::Stance high[] = {foot(0.2f), foot(0.2f)};
        CHECK_NEAR(limbs::body_offset(high), 0.2f, 1e-5f);
    }
    // The one that would have to fold too far raises the body, whatever the other one asks for, and never without end.
    {
        const limbs::Stance apart[] = {foot(0.7f), foot(-0.1f)};
        const float offset = limbs::body_offset(apart);
        CHECK(hip.y + offset - 0.7f >= limbs::reach_of(leg, 0.84f).shortest - 1e-4f, "%g m", offset);
        const limbs::Stance hole[] = {foot(-3.f), foot(-3.f)};
        CHECK_NEAR(limbs::body_offset(hole), -0.5f, 0.f);
    }
    // A foot far aside does not take the body down with it: the heel comes up instead.
    CHECK(foot(0.f, 0.15f).wanted > -0.01f && foot(0.f, 0.6f).wanted > -0.121f, "%g and %g m", foot(0.f, 0.15f).wanted,
        foot(0.f, 0.6f).wanted);
    // The same on a wall.
    const limbs::Stance wall[] = {
        limbs::stance_of({0.84f, 0.f, 0.f}, {}, {-0.2f, 0.f, 0.f}, {1.f, 0.f, 0.f}, leg, 0.84f, 0.24f)};
    CHECK_NEAR(limbs::body_offset(wall), -0.2f, 1e-5f);
}

TEST(limbs, a_heel_comes_up_before_the_knee_is_straight)
{
    tests::Random random;
    for (int i = 0; i < 2000; ++i)
    {
        // The foot stands behind the body, farther than the leg may reach.
        const Fvector hip{0.f, 0.9f, random(0.2f, 0.45f)}, ball{0.f, 0.03f, 0.13f};
        const Fmatrix flat = at(Fidentity, {0.f, 0.1f, 0.f});
        const float longest = flat.c.distance_to(hip) - random(0.f, 0.05f);
        Fmatrix ankle = flat;
        const float angle = limbs::raise_heel(ankle, ball, hip, longest, 50.f * degree);
        CHECK(ankle.c.distance_to(hip) < longest + 1e-4f, "%g m too long", ankle.c.distance_to(hip) - longest);
        CHECK(angle >= 0.f && angle < 50.f * degree && ankle.c.y >= flat.c.y - 1e-5f);
        CHECK_NEAR(ankle.c.distance_to(ball), flat.c.distance_to(ball), 1e-5f);
        // Never more than it may, and not at all when the leg is long enough.
        ankle = flat;
        CHECK_NEAR(limbs::raise_heel(ankle, ball, hip, 0.3f, 20.f * degree), 20.f * degree, 1e-5f);
        ankle = flat;
        CHECK_NEAR(limbs::raise_heel(ankle, ball, hip, flat.c.distance_to(hip) + 1e-3f, 1.f), 0.f, 0.f);
        CHECK(turned(ankle, flat) == 0.f);
    }
}

TEST(limbs, a_body_comes_where_it_is_wanted_in_time)
{
    limbs::Drift body;
    float before = 0.f, fastest = 0.f;
    for (int i = 0; i < 30; ++i)
    {
        body.follow(-0.2f, 0.5f, 1.f / 60.f);
        CHECK(body.now() <= before && body.now() >= -0.2f - 1e-5f, "it swings: %g after %g", body.now(), before);
        fastest = std::max(fastest, before - body.now());
        before = body.now();
    }
    CHECK_NEAR(before, -0.2f, 0.02f);
    CHECK(fastest < 0.012f, "it leaps by %g", fastest);
    // Time that stands moves nothing, and long steps end where short ones do.
    body.follow(0.3f, 0.1f, 0.f);
    CHECK_NEAR(body.now(), before, 1e-6f);
    limbs::Drift once;
    once.follow(-0.2f, 0.5f, 0.5f);
    CHECK_NEAR(once.now(), before, 1e-4f);
    // Put at a place, it has no speed left.
    body.put(0.1f);
    body.follow(0.1f, 0.5f, 0.1f);
    CHECK_NEAR(body.now(), 0.1f, 0.f);
}

TEST(limbs, where_a_body_will_be)
{
    const Fvector up{0.f, 1.f, 0.f};
    limbs::Course course;
    const auto place = [](const float time)
    {
        Fmatrix m = Fmatrix().rotateY(0.8f * time);
        m.c = {2.f * time, 0.f, 0.5f * time};
        return m;
    };
    course.reset(place(0.f), 0.f);
    CHECK(!course.known());
    CHECK_NEAR(course.after(1.f).c.magnitude(), 0.f, 0.f);
    for (int i = 1; i <= 30; ++i)
        course.follow(place(float(i) / 60.f), up, float(i) / 60.f);
    CHECK(course.known());
    const Fmatrix is = course.after(0.3f), must = place(0.8f);
    CHECK(is.c.distance_to(must.c) < 1e-3f && turned(is, must) < 1e-3f);
    // It is moved elsewhere: that is no speed.
    course.follow(at(Fidentity, {500.f, 0.f, 0.f}), up, 0.6f);
    CHECK(!course.known());
    CHECK_NEAR(course.after(1.f).c.x, 500.f, 1e-3f);
}

TEST(limbs, a_course_bends_and_stops)
{
    const Fvector up{0.f, 1.f, 0.f};
    for (const float rate : {30.f, 60.f, 144.f})
    {
        // Round a circle: the straight way would miss by a quarter of a metre.
        limbs::Course bend;
        const auto round = [](const float time) { return at(Fidentity, {3.f * sinf(time), 0.f, 3.f * cosf(time)}); };
        bend.reset(round(0.f), 0.f);
        for (int i = 1; i <= int(2.f * rate); ++i)
            bend.follow(round(float(i) / rate), up, float(i) / rate);
        CHECK(bend.after(0.4f).c.distance_to(round(2.4f).c) < 0.14f, "%g m", bend.after(0.4f).c.distance_to(round(2.4f).c));

        // It slows down, and will not go on beyond where it stops.
        limbs::Course stop;
        const auto slows = [](const float time)
        {
            const float after = std::max(0.f, time - 1.f);
            return at(Fidentity, {0.f, 0.f, 2.f * time - 2.f * after * after});
        };
        stop.reset(slows(0.f), 0.f);
        const int last = int(1.3f * rate);
        for (int i = 1; i <= last; ++i)
            stop.follow(slows(float(i) / rate), up, float(i) / rate);
        const float goes = stop.after(1.f).c.z - slows(float(last) / rate).c.z;
        CHECK(goes > 0.f && goes < 0.25f, "%g m", goes);
    }
}

TEST(limbs, a_stair_is_no_movement_of_the_body)
{
    const Fvector up{0.f, 1.f, 0.f};
    limbs::Course course;
    course.reset(Fidentity, 0.f);
    float stairs = 0.f;
    for (int i = 1; i <= 60; ++i)
        stairs += course.follow(at(Fidentity, {0.f, i < 30 ? 0.f : 0.15f, 0.025f * float(i)}), up, float(i) / 60.f);
    CHECK_NEAR(stairs, 0.15f, 1e-4f);
    CHECK_NEAR(course.velocity().y, 0.f, 1e-3f);
    CHECK_NEAR(course.velocity().z, 1.5f, 1e-2f);
    // Who falls goes down all the time: only the first of it may be taken for a stair.
    for (int i = 1; i <= 20; ++i)
    {
        const float stair =
            course.follow(at(Fidentity, {0.f, 0.15f - float(i) / 12.f, 1.5f}), up, 1.f + float(i) / 60.f);
        CHECK(i == 1 || stair == 0.f);
    }
    CHECK_NEAR(course.velocity().y, -5.f, 0.1f);
}

// The whole of it: a crawler with four legs on a wall and an animal on a slope, by the same calls.
TEST(limbs, four_feet_on_a_slope_and_on_a_wall)
{
    tests::Random random;
    for (int i = 0; i < 200; ++i)
    {
        const Fvector up = unit(random);
        Fmatrix body;
        body.j = up;
        body.k = Fvector().crossproduct(up, unit(random)).normalize();
        body.i.crossproduct(body.j, body.k);
        body.c = {random(-9.f, 9.f), random(-9.f, 9.f), random(-9.f, 9.f)};
        body._14_ = body._24_ = body._34_ = 0.f;
        body._44_ = 1.f;
        Fvector normal = up;
        Fmatrix().rotation(body.i, random(-20.f, 20.f) * degree).transform_dir(normal);
        const limbs::Contact contact = ground(body.c, normal);

        limbs::Joints legs[4];
        limbs::Shape shapes[4];
        limbs::Stance stances[4];
        float lengths[4];
        Fmatrix goals[4];
        for (int l = 0; l < 4; ++l)
        {
            const float bend = 40.f * degree, upper = 0.3f, lower = 0.3f;
            const float height = 0.1f + 2.f * upper * cosf(0.5f * bend);
            limbs::Joints& leg = legs[l];
            leg.hip = Fmatrix().rotation({1.f, 0.f, 0.f}, -0.5f * bend);
            leg.hip.c = {l & 1 ? 0.15f : -0.15f, height, l & 2 ? 0.35f : -0.35f};
            leg.knee = Fmatrix().rotation({1.f, 0.f, 0.f}, bend);
            leg.knee.c = {0.f, -upper, 0.f};
            leg.knee.mulA_43(leg.hip);
            leg.ankle = Fmatrix().rotation({1.f, 0.f, 0.f}, -0.5f * bend);
            leg.ankle.c = {0.f, -lower, 0.f};
            leg.ankle.mulA_43(leg.knee);
            for (Fmatrix* joint : {&leg.hip, &leg.knee, &leg.ankle})
                joint->mulA_43(body);
            shapes[l] = limbs::shape_of(leg, 110.f * degree);
            goals[l] = limbs::lay(footing(leg.ankle), contact, up, limbs::Lay::Stand);
            lengths[l] = leg.hip.c.distance_to(leg.ankle.c);
            stances[l] = limbs::stance_of(leg.hip.c, leg.ankle.c, goals[l].c, up, shapes[l], lengths[l], 0.24f);
        }
        const float offset = limbs::body_offset(stances);
        for (int l = 0; l < 4; ++l)
        {
            for (Fmatrix* joint : {&legs[l].hip, &legs[l].knee, &legs[l].ankle})
                joint->c.mad(up, offset);
            const Fvector toe = footing(goals[l]).toe;
            const float raised = limbs::raise_heel(
                goals[l], toe, legs[l].hip.c, std::max(0.96f * shapes[l].length(), lengths[l]), 50.f * degree);
            CHECK(raised < 10.f * degree, "a heel comes up by %g degrees", raised / degree);
            const float left = limbs::reach(legs[l], shapes[l], goals[l]);
            CHECK(left < 0.005f, "a foot is %g m from the ground, the body went %g", left, offset);
        }
    }
}
