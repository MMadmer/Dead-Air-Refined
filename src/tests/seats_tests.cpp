// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Seats: how a section says one, where a person gets out, how a wheel and a pedal follow a key, and how a gunner turns a
// mounted weapon and fires it.
#include "xrCore/xrCore.h"

#include "Common/world/ControlIntent.h"
#include "xrGame/base/combat/WeaponMount.h"
#include "xrGame/object/seats/ControlPace.h"
#include "xrGame/creature/seats/DriveCourse.h"
#include "xrGame/place/seats/ExitSearch.h"
#include "xrGame/object/seats/SeatDef.h"
#include "xrGame/object/seats/SeatGunner.h"
#include "xrGame/object/seats/TurretDef.h"

#include "check.h"

#include <functional>
#include <string>

namespace
{
constexpr float seat_dt = 1.f / 60.f;

// Flat ground at zero under everything; the test says what stands on it.
class RoomOfTest final : public ExitRoom
{
public:
    std::function<bool(const Fvector&)> free = [](const Fvector&) { return true; };
    std::function<bool(const Fvector&, const Fvector&)> open = [](const Fvector&, const Fvector&) { return true; };

    bool stands(const Fvector& point, Fvector& feet) const override
    {
        feet = point;
        return free(point);
    }
    bool passes(const Fvector& from, const Fvector& to) const override { return open(from, to); }
};

// A car two metres wide and four long, and a man on its left side.
ExitSearch exit_from_car()
{
    ExitSearch search;
    search.object = Fidentity;
    search.bounds.set(-1.f, 0.f, -2.f, 1.f, 1.5f, 2.f);
    search.from = {-0.4f, 0.9f, 0.f};
    search.radius = 0.3f;
    search.middle = 0.9f;
    return search;
}

SeatGun gun_along(const float heading, const float pitch)
{
    SeatGun gun;
    gun.muzzle = {0.f, 1.f, 0.f};
    gun.wanted.setHP(heading, pitch);
    gun.barrel = gun.wanted;
    return gun;
}

// One frame of a weapon that points where it is told at once; true: it fires.
bool gunner_frame(SeatGunner& gunner, SeatGun& gun, const SeatTarget* const target, const bool may_fire)
{
    ControlIntent intent;
    gunner.aim(gun, target, may_fire, seat_dt, intent);
    gun.wanted.setHP(gun.wanted.getH() - intent.look.x, gun.wanted.getP() - intent.look.y);
    gun.barrel = gun.wanted;
    return intent.is_held(ControlIntent::Fire);
}

float gunner_off(const SeatGun& gun, const Fvector& point)
{
    return Fvector(point).sub(gun.muzzle).normalize().dotproduct(gun.wanted);
}
} // namespace

// ---- the way out

TEST(seats, exit_named_first)
{
    const Fvector named[]{{5.f, 0.f, 0.f}, {0.f, 0.f, 6.f}};
    ExitSearch search = exit_from_car();
    search.named = named;
    RoomOfTest room;
    Fvector feet{};
    CHECK(search.find(room, feet));
    CHECK_NEAR(feet.x, 5.f, 0.001f);

    room.free = [](const Fvector& point) { return point.x < 4.f; };
    CHECK(search.find(room, feet));
    CHECK_NEAR(feet.z, 6.f, 0.001f);
}

TEST(seats, exit_on_his_side)
{
    Fvector feet{};
    CHECK(exit_from_car().find(RoomOfTest(), feet));
    CHECK(feet.x < -1.3f && feet.x > -1.6f, "%f", feet.x);
    CHECK_NEAR(feet.y, 0.f, 0.001f);
    CHECK_NEAR(feet.z, 0.f, 0.01f);
}

TEST(seats, exit_beside_a_turned_object)
{
    ExitSearch search = exit_from_car();
    search.object.rotateY(PI_DIV_2);
    Fvector feet{};
    CHECK(search.find(RoomOfTest(), feet));
    CHECK(feet.x < -2.3f && feet.x > -2.6f, "%f", feet.x);
}

TEST(seats, exit_not_through_a_wall)
{
    const ExitSearch search = exit_from_car();
    RoomOfTest room;
    Fvector feet{};
    // There is room behind the wall on his side, and the wall is between.
    room.open = [](const Fvector&, const Fvector& to) { return to.x > -1.2f; };
    CHECK(search.find(room, feet));
    CHECK(feet.x > -1.2f, "%f", feet.x);
}

TEST(seats, exit_on_top_or_nowhere)
{
    const ExitSearch search = exit_from_car();
    RoomOfTest room;
    room.free = [](const Fvector& point) { return point.y > 1.f; };
    Fvector feet{};
    CHECK(search.find(room, feet));
    CHECK_NEAR(feet.y, 1.5f, 0.001f);

    room.free = [](const Fvector&) { return false; };
    feet = {7.f, 7.f, 7.f};
    CHECK(!search.find(room, feet));
    CHECK_NEAR(feet.x, 7.f, 0.f);
}

// ---- what a section says

TEST(seats, def_reads_section)
{
    std::string text = R"([test_seat]
seat_role = gunner
seat_turret = roof
seat_offset = 0.7, 0.4, 0.1
seat_angle = 90, 0, 0
seat_shown = off
seat_pose = sit_idle_0, idle_0
allow_weapon = on
lock_exit = on
camera_first = test_first_cam
camera_free = test_free_cam
exit_points = 1, 0, 0, -1, 0, 2
exit_pos = 0, 0, -4
)";
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);
    SeatDef def;
    def.read(ini, "test_seat");

    CHECK(def.role == SeatRole::Gunner && def.turret == "roof");
    CHECK(def.placed && !def.bone.size());
    CHECK_NEAR(def.offset.y, 0.4f, 0.0001f);
    CHECK_NEAR(def.angle.x, PI_DIV_2, 0.0001f);
    CHECK(!def.shown && def.allow_weapon && def.lock_exit && !def.lock_enter);
    CHECK(def.poses[SeatDef::Straight].size() == 2 && def.poses[SeatDef::Left].empty());
    CHECK(def.cameras[SeatDef::First] == "test_first_cam" && !def.cameras[SeatDef::Chase].size());
    CHECK(def.cameras[SeatDef::Free] == "test_free_cam");
    CHECK(def.exits.size() == 3);
    if (def.exits.size() == 3)
    {
        CHECK_NEAR(def.exits[0].z, -4.f, 0.0001f);
        CHECK_NEAR(def.exits[2].z, 2.f, 0.0001f);
    }
}

TEST(seats, def_keeps_what_class_says)
{
    std::string text = R"([test_silent]
[test_wrong]
seat_role = pilot
exit_pos = 0, 0, 0
)";
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);
    for (const pcstr section : {"test_silent", "test_wrong"})
    {
        SeatDef def;
        def.role = SeatRole::Driver;
        def.exits.push_back({1.f, 0.f, 0.f});
        def.cameras[SeatDef::First] = "class_cam";
        def.read(ini, section);
        CHECK(def.role == SeatRole::Driver, "%s", section);
        CHECK(!def.placed && def.shown, "%s", section);
        CHECK(def.exits.size() == 1, "%s", section);
        CHECK(def.cameras[SeatDef::First] == "class_cam", "%s", section);
    }
}

TEST(seats, every_gunner_has_a_weapon_of_his_own)
{
    const xr_vector<shared_str> turrets{"bow", "roof", "stern"};
    const auto shared = [&](const xr_vector<shared_str>& named, const xr_vector<u16>& wanted) {
        return share_turrets(named, turrets) == wanted;
    };
    CHECK(shared({}, {}));
    CHECK(shared({"", ""}, {0, 1}));
    // Who names none leaves alone the one somebody after him names.
    CHECK(shared({"", "bow"}, {1, 0}));
    // One is for one: the second who names it, a name nobody has and the fourth of four are left without.
    CHECK(shared({"roof", "roof", "keel"}, {1, no_turret, no_turret}));
    CHECK(shared({"", "", "", ""}, {0, 1, 2, no_turret}));
    CHECK(share_turrets(xr_vector<shared_str>{""}, {}) == xr_vector<u16>{no_turret});
}

TEST(seats, a_weapon_is_put_away_where_nobody_allows_it)
{
    std::string text = R"([test_silent]
[test_armed]
allow_weapon = on
)";
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);

    SeatDef turret;
    turret.read(ini, "test_silent");
    CHECK(!turret.allow_weapon && !turret.shows_hands());

    // A car says that the hands are before his eyes, and that is no leave to carry a weapon in them.
    SeatDef car;
    car.hands_in_view = true;
    car.read(ini, "test_silent");
    CHECK(!car.allow_weapon && car.shows_hands());

    for (const bool in_view : {false, true})
    {
        SeatDef armed;
        armed.hands_in_view = in_view;
        armed.read(ini, "test_armed");
        CHECK(armed.allow_weapon && armed.shows_hands());
    }
}

TEST(seats, def_reads_what_the_hands_hold)
{
    std::string text = R"([test_driver]
seat_hand_left = bone_steer, -0.18, 0.02, 0, 90, 0, 180
seat_hand_right = bone_steer, 0.18, 0.02, 0
seat_foot_right = bone_pedal, 0, 0.1
seat_wheel_pace = 2.5
seat_pedal_pace = 4
seat_damage_share = 0.4
[test_open]
seat_damage_share = 3
)";
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);
    SeatDef def;
    def.read(ini, "test_driver");
    const SeatDef::Anchor& left = def.anchors[LimbHolds::LeftHand];
    const SeatDef::Anchor& right = def.anchors[LimbHolds::RightHand];
    CHECK(left.bone == "bone_steer" && left.turned);
    CHECK_NEAR(left.offset.x, -0.18f, 0.0001f);
    CHECK_NEAR(left.angle.x, PI_DIV_2, 0.0001f);
    CHECK_NEAR(left.angle.z, PI, 0.0001f);
    CHECK(right.bone == "bone_steer" && !right.turned);
    CHECK_NEAR(right.offset.x, 0.18f, 0.0001f);
    // Two numbers are no place, and nobody asked for the other foot.
    CHECK(!def.anchors[LimbHolds::RightFoot].bone.size() && !def.anchors[LimbHolds::LeftFoot].bone.size());
    CHECK_NEAR(def.pace.wheel, 2.5f, 0.f);
    CHECK_NEAR(def.pace.pedal, 4.f, 0.f);
    CHECK_NEAR(def.damage_share, 0.4f, 0.f);

    SeatDef open;
    CHECK(open.damage_share == 1.f && open.pace.wheel == 0.f && open.pace.pedal == 0.f);
    open.read(ini, "test_open");
    CHECK(open.damage_share == 1.f);
}

// ---- the controls

TEST(seats, controls_without_a_pace_are_at_once_where_they_are_wanted)
{
    PacedControls controls;
    for (const float wanted : {1.f, 0.3f, 0.f, 0.7f})
    {
        ControlIntent intent;
        intent.throttle = wanted;
        intent.brake = 1.f - wanted;
        intent.steer = 2.f * wanted - 1.f;
        const ControlIntent asked = intent;
        controls.follow(intent, {}, seat_dt);
        CHECK(intent.throttle == asked.throttle && intent.brake == asked.brake && intent.steer == asked.steer);
    }
}

TEST(seats, controls_take_their_time_at_any_frame_rate)
{
    constexpr ControlPace pace{.wheel = 2.f, .pedal = 4.f};
    for (const int frames : {3, 30, 144})
    {
        PacedControls controls;
        const auto quarter = [&](const float steer, const float throttle) {
            ControlIntent now;
            for (int frame = 0; frame < frames; ++frame)
            {
                now = {};
                now.steer = steer;
                now.throttle = throttle;
                controls.follow(now, pace, 0.25f / float(frames));
            }
            return now;
        };
        ControlIntent now = quarter(1.f, 0.6f);
        CHECK_NEAR(now.steer, 0.5f, 0.001f);
        CHECK_NEAR(now.throttle, 0.6f, 0.001f);
        now = quarter(1.f, 1.f);
        CHECK_NEAR(now.steer, 1.f, 0.001f);
        // The wheel goes back as it came, and a foot is off the pedal at once.
        now = quarter(0.f, 0.f);
        CHECK_NEAR(now.steer, 0.5f, 0.001f);
        CHECK(now.throttle == 0.f);
        now = quarter(-1.f, 0.f);
        CHECK_NEAR(now.steer, 0.f, 0.001f);
    }
}

// ---- the gunner

TEST(seats, gunner_turns_and_fires)
{
    const Fvector points[]{{20.f, 1.f, 0.f}, {-15.f, 6.f, 15.f}, {0.f, 0.f, -30.f}};
    for (const Fvector& point : points)
    {
        SeatGunner gunner;
        SeatGun gun = gun_along(0.f, 0.f);
        const SeatTarget target{point};
        int fired = 0;
        for (int frame = 0; frame < 600; ++frame)
        {
            const Fvector before = gun.wanted;
            if (gunner_frame(gunner, gun, &target, true))
            {
                ++fired;
                // Of the barrel as it was when he pulled the trigger.
                CHECK(Fvector(point).sub(gun.muzzle).normalize().dotproduct(before) > 0.99f, "at %f", point.x);
            }
            CHECK(angle_difference(before.getH(), gun.wanted.getH()) < 0.03f, "at %f", point.x);
        }
        CHECK(gunner_off(gun, point) > 0.9999f, "at %f", point.x);
        // In bursts: neither without a pause nor hardly ever.
        CHECK(fired > 200 && fired < 500, "%d frames at %f", fired, point.x);
    }
}

TEST(seats, gunner_turns_the_short_way)
{
    SeatGunner gunner;
    SeatGun gun = gun_along(deg2rad(170.f), 0.f);
    const SeatTarget target{Fvector().setHP(deg2rad(-170.f), 0.f).mul(20.f).add(gun.muzzle)};
    for (int frame = 0; frame < 30; ++frame)
        gunner_frame(gunner, gun, &target, false);
    CHECK(gunner_off(gun, target.point) > 0.9999f);
}

TEST(seats, driver_looks_between_the_places_he_goes_by)
{
    DriveCourse course;
    course.add({0.f, 0.f, 0.f}, 4);
    CHECK(!course.ahead_at(0), "the way he looks at the last place is as it comes");
    course.add({10.f, 3.f, 0.f}, 5);
    course.add({10.f, 3.f, 10.f}, 6);
    // From nowhere towards the next, and round the corner by its middle.
    CHECK(course.ahead_at(0)->distance_to({1.f, 0.f, 0.f}) < 1e-4f);
    CHECK(course.ahead_at(1)->distance_to(Fvector{1.f, 0.f, 1.f}.normalize()) < 1e-4f);
    CHECK(!course.ahead_at(2));

    CHECK(course.passed() == DriveCourse::NoPlace);
    course.pass(true);
    CHECK(course.passed() == 4 && course.left() == 2 && course.stop(0).id == 5);
    CHECK(course.ahead_at(0)->distance_to(Fvector{1.f, 0.f, 1.f}.normalize()) < 1e-4f, "he comes from where he was");
    // A place he found no way to is none he was at.
    course.pass(false);
    CHECK(course.passed() == 4 && course.stop(0).id == 6);
    // He goes back the way he came.
    course.add({0.f, 0.f, 0.f}, 4);
    CHECK(!course.ahead_at(0));

    course.look_there(Fvector{0.f, 0.f, 1.f});
    CHECK(course.ahead_at(1)->z == 1.f);
    course.clear();
    CHECK(course.left() == 0 && course.passed() == DriveCourse::NoPlace);
}

TEST(seats, gunner_leads_who_runs)
{
    // Somebody runs across at fifty metres; the gun itself is carried the other way.
    constexpr float bullet_speed = 400.f;
    const Fvector runs{6.f, 0.f, 0.f}, carried{-15.f, 0.f, 4.f};
    SeatGunner gunner;
    SeatGun gun = gun_along(0.f, 0.f);
    gun.carried = carried;
    gun.bullet_speed = bullet_speed;
    SeatTarget target{{-12.f, 1.f, 50.f}, runs};
    int fired = 0;
    for (int frame = 0; frame < 240; ++frame)
    {
        target.point.mad(runs, seat_dt);
        gun.muzzle.mad(carried, seat_dt);
        if (!gunner_frame(gunner, gun, &target, true) || frame < 60)
            continue;
        ++fired;
        // The bullet of this frame goes along the barrel, and he runs on.
        const Fvector from = gun.muzzle;
        const float speed = combat::speed_along(gun.barrel, carried, bullet_speed);
        float time = 0.f;
        for (int pass = 0; pass < 4; ++pass)
            time = Fvector(target.point).mad(runs, time).distance_to(from) / speed;
        const Fvector there = Fvector(target.point).mad(runs, time), bullet = Fvector(from).mad(gun.barrel, speed * time);
        CHECK(there.distance_to(bullet) < 0.25f, "frame %d: %f", frame, there.distance_to(bullet));
    }
    CHECK(fired > 60, "%d", fired);
}

TEST(seats, gunner_keeps_aim_while_the_platform_turns)
{
    // The platform turns under him faster than his look goes round, and by itself takes the weapon along.
    constexpr float platform_turns = 2.5f;
    SeatGunner gunner;
    SeatGun gun = gun_along(0.f, 0.f);
    const SeatTarget target{{10.f, 1.f, 30.f}};
    for (int frame = 0; frame < 300; ++frame)
    {
        gun.wanted.setHP(gun.wanted.getH() + platform_turns * seat_dt, gun.wanted.getP());
        gun.barrel = gun.wanted;
        gunner_frame(gunner, gun, &target, false);
        CHECK(frame < 60 || gunner_off(gun, target.point) > 0.9999f, "frame %d", frame);
    }
}

TEST(seats, gunner_holds_fire)
{
    const SeatTarget target{{0.f, 1.f, 20.f}};
    SeatGunner gunner;
    SeatGun gun = gun_along(0.f, 0.f);
    for (int frame = 0; frame < 120; ++frame)
        CHECK(!gunner_frame(gunner, gun, &target, false));

    // Without anybody to aim at the weapon stays as it is.
    const Fvector before = gun.wanted;
    for (int frame = 0; frame < 120; ++frame)
        CHECK(!gunner_frame(gunner, gun, nullptr, true));
    CHECK_NEAR(gun.wanted.distance_to(before), 0.f, 0.0001f);
}
