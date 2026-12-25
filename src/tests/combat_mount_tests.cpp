// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the stationary gun, the car and the helicopter of release 1.6.8 worked out is written here as they had it, and the one
// turret is held to it.
#include "xrCore/xrCore.h"

#include "xrGame/base/combat/Turret.h"
#include "xrGame/base/combat/WeaponCore.h"

#include "check.h"

#include <vector>

namespace
{
constexpr float frame = 1.f / 60.f;

Fmatrix at(const Fvector& place)
{
    Fmatrix m;
    m.translate(place);
    return m;
}

// The angles of a gun that stood on two bones with no rotation of their own.
struct ReleasedGun
{
    Fvector2 pitch_limits, heading_limits;
    float pitch{}, heading{}, wish_pitch{}, wish_heading{};
    bool reaches{};

    void aim(const Fvector& for_pitch, const Fvector& for_heading)
    {
        const float x = angle_normalize_signed(-Fvector(for_pitch).normalize().getP());
        const float y = angle_normalize_signed(-Fvector(for_heading).normalize().getH());
        wish_pitch = clampr(x, -pitch_limits.y, -pitch_limits.x);
        wish_heading = clampr(y, -heading_limits.y, -heading_limits.x);
        reaches = fsimilar(x, wish_pitch, EPS_L) && fsimilar(y, wish_heading, EPS_L);
    }

    void turn(float slowest, float fastest, float slack, float dt)
    {
        pitch = angle_inertion_var(pitch, wish_pitch, slowest, fastest, slack, dt);
        heading = angle_inertion_var(heading, wish_heading, slowest, fastest, slack, dt);
    }
};

// Where the barrel looks when its bones are turned as the turret says.
Fvector barrel_of(const combat::Hinge& barrel, const combat::Hinge& tower, const combat::Turret::Angles& angles,
    Fvector& place)
{
    Fmatrix turn, tower_now, back, on_tower, barrel_now;
    turn.rotateY(angles.heading);
    tower_now.mul_43(tower.rest, turn);
    back.invert(tower.rest);
    on_tower.mul_43(back, barrel.rest);
    barrel_now.mul_43(tower_now, on_tower);
    turn.rotateX(angles.pitch);
    barrel_now.mulB_43(turn);
    place = barrel_now.c;
    return barrel_now.k;
}
} // namespace

TEST(combat_mount, a_turret_turns_as_the_three_did)
{
    struct Kind
    {
        const char* name;
        combat::Slew slew;
        Fvector2 pitch, heading;
    };
    const Kind kinds[]{
        {"stationary", {.5f, 3.5f, PI_DIV_6}, {-.4f, .5f}, {-.9f, .8f}},
        {"car", {.2f, 1.5f, PI}, {-.1f, .7f}, {-1.4f, 1.4f}},
        {"helicopter", {PI, PI, PI}, {-.52f, 0.f}, {-.52f, .52f}},
    };
    const Fvector place{0.f, 1.5f, 2.f};
    for (const Kind& kind : kinds)
    {
        combat::Turret turret({at(place), kind.pitch}, {at(place), kind.heading}, kind.slew);
        ReleasedGun gun{kind.pitch, kind.heading};
        tests::Random random{7};
        for (int i = 0; i < 4000; ++i)
        {
            if (i % 40 == 0)
            {
                const Fvector target{random(-30.f, 30.f), random(-15.f, 15.f), random(5.f, 60.f)};
                const Fvector way = Fvector().sub(target, place);
                i % 80 ? turret.aim_at(target) : turret.aim_along(way);
                gun.aim(way, way);
                CHECK(turret.reaches() == gun.reaches, "%s, frame %d", kind.name, i);
            }
            const float dt = random(.002f, .05f);
            turret.turn(dt);
            gun.turn(kind.slew.slowest, kind.slew.fastest, kind.slew.slack, dt);
            CHECK_NEAR(turret.now().pitch, gun.pitch, 1e-4f, "%s, frame %d", kind.name, i);
            CHECK_NEAR(turret.now().heading, gun.heading, 1e-4f, "%s, frame %d", kind.name, i);
        }
    }
}

TEST(combat_mount, a_turret_points_at_its_target_however_its_bones_lie)
{
    tests::Random random{11};
    for (int i = 0; i < 500; ++i)
    {
        combat::Hinge tower, barrel;
        tower.rest.setHPB(random(-PI, PI), 0.f, 0.f);
        tower.rest.c.set(random(-1.f, 1.f), random(0.f, 3.f), random(-1.f, 1.f));
        // The barrel sits ahead of the tower's axis, tilted.
        Fmatrix on_tower;
        on_tower.setHPB(0.f, random(-.6f, .6f), 0.f);
        on_tower.c.set(0.f, random(0.f, 1.f), random(0.f, 1.f));
        barrel.rest.mul_43(tower.rest, on_tower);

        combat::Turret turret(barrel, tower, {100.f, 100.f, PI});
        const Fvector target{random(-50.f, 50.f), random(-10.f, 20.f), random(-50.f, 50.f)};
        if (_sqr(target.x) + _sqr(target.z) < 25.f)
            continue;

        turret.aim_at(target);
        turret.turn(1.f);
        CHECK(turret.on_target(1e-3f), "target %d", i);
        Fvector place;
        Fvector looks = barrel_of(barrel, tower, turret.now(), place);
        CHECK_NEAR(looks.dotproduct(Fvector().sub(target, place).normalize()), 1.f, 1e-5f, "target %d", i);

        const Fvector way = Fvector(target).normalize();
        turret.aim_along(way);
        turret.turn(1.f);
        looks = barrel_of(barrel, tower, turret.now(), place);
        CHECK_NEAR(looks.dotproduct(way), 1.f, 1e-5f, "direction %d", i);
    }
}

TEST(combat_mount, a_hinge_does_not_pass_behind_its_limits)
{
    // 170 degrees to either side: the shorter way from one end to the other is through the back.
    const float end = deg2rad(170.f);
    combat::Turret turret({}, {Fidentity, {-end, end}}, {1.f, 1.f, PI});
    turret.aim_along(Fvector().setHP(end, 0.f));
    turret.turn(100.f);
    const float from = turret.now().heading;
    CHECK_NEAR(_abs(from), end, 1e-3f);
    turret.aim_along(Fvector().setHP(-end, 0.f));
    for (int i = 0; i < 100; ++i)
    {
        turret.turn(frame);
        CHECK(_abs(turret.now().heading) <= end + EPS_L);
    }
    CHECK_NEAR(_abs(turret.now().heading - from), 100 * frame, 1e-3f);

    // One that goes all the way round takes it.
    combat::Turret round({}, {}, {1.f, 1.f, PI});
    round.aim_along(Fvector().setHP(end, 0.f));
    round.turn(100.f);
    round.aim_along(Fvector().setHP(-end, 0.f));
    round.turn(deg2rad(20.f) + EPS_L);
    CHECK(round.on_target(1e-3f));
}

TEST(combat_mount, a_carried_muzzle_gives_its_speed_to_the_bullet)
{
    const Fvector ahead{0.f, 0.f, 1.f};
    CHECK(combat::speed_along(ahead, {}, 713.f) == 713.f);
    CHECK_NEAR(combat::speed_along(ahead, {0.f, 0.f, 30.f}, 700.f), 730.f, .01f);
    CHECK_NEAR(combat::speed_along(ahead, {0.f, 0.f, -30.f}, 700.f), 670.f, .01f);

    // The gun is laid against the drift: its own speed is what remains when the platform's is taken off.
    tests::Random random{3};
    for (int i = 0; i < 200; ++i)
    {
        const Fvector carried{random(-60.f, 60.f), random(-20.f, 20.f), random(-60.f, 60.f)};
        const Fvector way = Fvector().set(random(-1.f, 1.f), random(-1.f, 1.f), random(.1f, 1.f)).normalize();
        const float speed = combat::speed_along(way, carried, 700.f);
        CHECK_NEAR(Fvector().mul(way, speed).sub(carried).magnitude(), 700.f, .05f, "%d", i);
    }
}

TEST(combat_mount, a_bullet_meets_what_moves)
{
    const Fvector way{30.f, -2.f, 80.f};
    CHECK(combat::meeting(way, {}, {5.f, 0.f, 0.f}, 700.f).distance_to(way) < 1e-3f);

    tests::Random random{11};
    for (int i = 0; i < 200; ++i)
    {
        const Fvector there{random(-90.f, 90.f), random(-10.f, 10.f), random(10.f, 90.f)};
        const Fvector velocity{random(-15.f, 15.f), random(-2.f, 2.f), random(-15.f, 15.f)};
        const Fvector carried{random(-20.f, 20.f), 0.f, random(-20.f, 20.f)};
        const Fvector met = combat::meeting(there, velocity, carried, 500.f);
        const float distance = met.magnitude();
        const float time = distance / combat::speed_along(Fvector().div(met, distance), carried, 500.f);
        CHECK(Fvector().mad(there, velocity, time).distance_to(met) < .02f, "%d", i);
    }
}

TEST(combat_mount, a_turret_knows_what_it_can_reach)
{
    combat::Hinge tower, barrel;
    tower.limits = {-deg2rad(60.f), deg2rad(60.f)};
    barrel.limits = {-deg2rad(10.f), deg2rad(30.f)};
    combat::Turret turret(barrel, tower, {1.f, 1.f, PI});
    turret.aim_at({0.f, 0.f, 10.f});
    const combat::Turret::Angles before = turret.wish();
    CHECK(turret.can_reach({5.f, 0.f, 10.f}));
    CHECK(!turret.can_reach({10.f, 0.f, 1.f}) && !turret.can_reach({0.f, 0.f, -10.f}));
    CHECK(!turret.can_reach({0.f, 20.f, 10.f}) && !turret.can_reach({0.f, -20.f, 10.f}));
    CHECK(turret.wish().heading == before.heading && turret.wish().pitch == before.pitch, "it is not aimed by the question");
    turret.aim_at({10.f, 0.f, 1.f});
    CHECK(!turret.reaches());
}

TEST(combat_mount, a_point_of_a_turning_body_moves)
{
    Fmatrix before, now;
    before.setHPB(0.f, 0.f, 0.f);
    before.c.set(100.f, 0.f, 50.f);
    now.setHPB(1.f * frame, 0.f, 0.f);
    now.c.set(100.f, 0.f, 50.f + 10.f * frame);

    const Fvector centre = combat::speed_of({}, before, now, frame);
    CHECK_NEAR(centre.z, 10.f, .01f);
    CHECK_NEAR(centre.x, 0.f, .01f);
    // Three metres ahead of the axis at one radian a second.
    const Fvector nose = combat::speed_of({0.f, 0.f, 3.f}, before, now, frame);
    CHECK_NEAR(_abs(nose.x), 3.f, .05f);

    now.c.set(-400.f, 0.f, 0.f);
    CHECK(fis_zero(combat::speed_of({}, before, now, frame).magnitude()), "a body that was put elsewhere");
    CHECK(fis_zero(combat::speed_of({}, before, now, 0.f).magnitude()), "no time has passed");
}

TEST(combat_mount, a_late_shot_leaves_along_the_line_of_its_moment)
{
    combat::WeaponCore core;
    core.pull();
    const auto line_at = [](float time) {
        return combat::Line{{time * 10.f, 0.f, 0.f}, Fvector().setHP(time, 0.f)};
    };

    // 3000 rounds a minute at 20 frames a second: two or three shots a frame, evenly apart in time and in place.
    constexpr float interval = .02f, dt = .05f;
    std::vector<float> places;
    float time = 0.f;
    for (int i = 0; i < 40; ++i)
    {
        core.advance(dt, core.firing());
        time += dt;
        core.fire(line_at(time), [&](const combat::Line& line) {
            CHECK_NEAR(line.position.x, (time - core.late()) * 10.f, 1e-3f);
            CHECK_NEAR(line.direction.dotproduct(line_at(time - core.late()).direction), 1.f, 1e-4f);
            places.push_back(line.position.x);
            return interval;
        });
    }
    for (size_t i = 1; i < places.size(); ++i)
        CHECK_NEAR(places[i] - places[i - 1], interval * 10.f, 2e-3f, "shot %zu", i);
    CHECK(places.size() > 90, "%zu shots", places.size());

    // A shot that does not leave ends the frame's fire and costs nothing.
    int asked = 0;
    core.advance(dt, true);
    core.fire(line_at(time + dt), [&](const combat::Line&) {
        ++asked;
        return 0.f;
    });
    CHECK(asked == 1);
    CHECK(core.due());
}

TEST(combat_mount, a_silent_weapon_is_rested)
{
    combat::WeaponCore core;
    CHECK(core.rested(10.f, 1.5f), "the first shot");
    CHECK(!core.rested(11.f, 1.5f));
    CHECK(!core.rested(12.f, 1.5f), "the shot before counts, rested or not");
    CHECK(core.rested(13.5f, 1.5f));
    CHECK(core.rested(13.5f, 0.f));
}
