// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Vehicles: what a section makes of one, what the pedals mean, and how the engine and the gearbox answer them. How a
// vehicle goes over the ground by them is a matter of the physics suite.
#include "physics_stage.h"

#include "xrGame/object/seats/TurretDef.h"
#include "xrGame/object/vehicles/ChassisDef.h"
#include "xrGame/object/vehicles/VehicleText.h"

#include "check.h"

#include <cmath>

using namespace physics_stage;

namespace
{
using Way = Pedals::Way;

constexpr float step = 0.01f;
constexpr float a_turn_a_minute = PI_MUL_2 / 60.f;

// 96 kW that the wheels get, three gears ahead.
DriveTrainDef engine()
{
    DriveTrainDef def;
    def.power = 96000.f;
    def.idles = 800.f * a_turn_a_minute;
    def.torque_at = 3000.f * a_turn_a_minute;
    def.power_at = 5000.f * a_turn_a_minute;
    def.tops = 6000.f * a_turn_a_minute;
    def.tank = 40.f;
    def.burns = 0.00001f;
    def.shifts_itself = true;
    def.gears = {{-14.f, 0.f, 0.f}, {14.f, 0.f, 5200.f * a_turn_a_minute},
        {8.f, 2500.f * a_turn_a_minute, 5500.f * a_turn_a_minute}, {4.8f, 2500.f * a_turn_a_minute, def.tops}};
    return def;
}

// What the engine drives when nothing slips: so heavy a wheel, kg m2.
struct Load
{
    DriveTrain& train;
    float inertia{140.f};
    float rate{};

    void run(const Way way, const float pedal, const float seconds)
    {
        for (float at = 0.f; at < seconds; at += step)
        {
            const DriveTrain::Work work = train.step({way, pedal, 0.f}, rate, step);
            const float torque = work.drives ? work.torque * (work.rate > rate ? 1.f : -1.f) : -std::copysign(work.drag, rate);
            const float change = torque / inertia * step;
            // A torque that would turn it past where it is to stand is not that hard any more.
            const float to = work.drives ? work.rate : 0.f;
            rate = std::abs(change) >= std::abs(to - rate) && change * (to - rate) > 0.f ? to : rate + change;
        }
    }
};
} // namespace

TEST(vehicles, a_pedal_means_what_the_vehicle_does)
{
    Pedals pedals(1.f);
    Pedals::Meant meant = pedals.step(0.5f, 0.f, 0.f, true, step);
    CHECK(meant.way == Way::Ahead && meant.pedal == 0.5f && meant.brakes == 0.f);
    CHECK(pedals.step(0.5f, 0.f, 20.f, true, step).way == Way::Ahead);
    CHECK(pedals.step(0.f, 0.f, 20.f, true, step).way == Way::None);

    // The second one brakes, harder and harder, until it stands, and then drives it back.
    for (float at = 0.f; at < 0.495f; at += step)
        meant = pedals.step(0.f, 1.f, 10.f, true, step);
    CHECK(meant.way == Way::None);
    CHECK_NEAR(meant.brakes, 0.5f, 0.02f);
    for (float at = 0.f; at < 2.f; at += step)
        meant = pedals.step(0.f, 0.5f, 10.f, true, step);
    CHECK_NEAR(meant.brakes, 0.5f, 1e-4f, "a pedal half way down");
    CHECK(pedals.step(0.f, 1.f, 0.f, true, step).way == Way::Back);
    CHECK(pedals.step(0.f, 1.f, -5.f, true, step).way == Way::Back);

    // Against its way the first one brakes it.
    meant = pedals.step(1.f, 0.f, -5.f, true, step);
    CHECK(meant.way == Way::None && meant.brakes > 0.f);
    CHECK(pedals.step(1.f, 0.f, 0.f, true, step).way == Way::Ahead);
    CHECK(pedals.step(1.f, 0.f, -0.5f, true, step).way == Way::Ahead, "it rolls back a little as it sets off");

    // Both of them brake, whichever was first.
    CHECK(pedals.step(1.f, 1.f, 5.f, true, step).brakes > 0.f);
    CHECK(pedals.step(1.f, 1.f, 5.f, true, step).way == Way::None);
}

TEST(vehicles, without_an_engine_the_pedals_brake_alone)
{
    Pedals pedals(step);
    Pedals::Meant meant = pedals.step(1.f, 0.f, 0.f, false, step);
    CHECK(meant.way == Way::None && meant.brakes == 0.f);
    meant = pedals.step(0.f, 1.f, 5.f, false, step);
    CHECK(meant.way == Way::None && meant.brakes == 1.f);
    meant = pedals.step(0.f, 1.f, 0.f, false, step);
    CHECK(meant.way == Way::None && meant.brakes == 1.f, "it goes on holding what stands");
}

TEST(vehicles, an_engine_has_its_power_and_its_torque_where_it_says)
{
    const DriveTrain train(engine());
    const DriveTrainDef& def = train.def();
    CHECK_NEAR(train.power_at(def.power_at), def.power, 1.f);
    for (float turns = def.idles; turns <= def.tops; turns += 10.f)
    {
        CHECK(train.power_at(turns) <= def.power + 1.f, "%.0f rad/s", turns);
        CHECK(train.torque_at(turns) <= train.torque_at(def.torque_at), "%.0f rad/s", turns);
    }
    CHECK_NEAR(train.strongest(), train.torque_at(def.torque_at) * 14.f, 0.1f);
    CHECK_NEAR(train.fastest(3), def.tops / 4.8f, 1e-3f);
    CHECK(train.fastest(0) < 0.f);

    // A section that has the two the wrong way round, or at one place, has an engine all the same.
    DriveTrainDef odd = engine();
    odd.torque_at = odd.power_at;
    const DriveTrain other(odd);
    CHECK(_valid(other.torque_at(300.f)) && other.torque_at(300.f) > 0.f);
}

TEST(vehicles, an_engine_starts_idles_and_burns)
{
    DriveTrain train(engine());
    CHECK(!train.runs() && train.fuel() == 40.f);
    CHECK(train.step({}, 0.f, step).drives == false && train.turns() == 0.f, "a dead engine makes no turns");
    CHECK(train.start() && !train.start());
    Load wheels{train};
    wheels.run(Way::None, 0.f, 1.f);
    CHECK_NEAR(train.turns(), train.def().idles, 0.5f);
    CHECK_NEAR(40.f - train.fuel(), train.def().idles * train.def().burns, 2e-5f, "of a second");

    train.add_fuel(100.f);
    CHECK(train.fuel() == 40.f, "a tank is full once");
    train.set_fuel(0.0005f);
    wheels.run(Way::None, 0.f, 2.f);
    CHECK(!train.runs() && train.turns() == 0.f && train.fuel() >= 0.f);
    CHECK(!train.start(), "there is nothing to burn");
}

TEST(vehicles, a_gearbox_follows_the_turns)
{
    DriveTrain train(engine());
    train.start();
    Load wheels{train};
    wheels.run(Way::None, 0.f, 2.f);
    CHECK(train.gear() == 1 && train.shifts() == 0);
    float before = 0.f;
    u32 gear = 1;
    for (int second = 0; second < 40; ++second)
    {
        wheels.run(Way::Ahead, 1.f, 1.f);
        CHECK(wheels.rate >= before - 0.5f, "after %d s it goes slower", second);
        CHECK(train.gear() >= gear, "after %d s it shifts down", second);
        CHECK(train.turns() <= train.def().tops + 0.1f);
        before = wheels.rate;
        gear = train.gear();
    }
    CHECK(gear == 3 && train.shifts() == 2, "gear %u after %u shifts", gear, train.shifts());
    CHECK(wheels.rate > 0.8f * train.fastest(3) && wheels.rate <= train.fastest(3) + 0.1f, "%.1f rad/s", wheels.rate);

    // Nobody presses a pedal: it is slowed down by its engine, and the gears go down.
    wheels.run(Way::None, 0.f, 120.f);
    CHECK(train.runs() && train.gear() == 1, "gear %u", train.gear());
    CHECK(wheels.rate < 0.2f * before);

    wheels.rate = 0.f;
    wheels.run(Way::Back, 1.f, 5.f);
    CHECK(train.gear() == 0 && wheels.rate < -5.f, "gear %u, %.1f rad/s", train.gear(), wheels.rate);
    wheels.run(Way::Back, 1.f, 40.f);
    CHECK(train.gear() == 0 && wheels.rate >= train.fastest(0) - 0.1f);
}

// By hand a gear stays until it is changed, and an engine set off from in the third stalls under a pedal that is all down.
TEST(vehicles, a_gearbox_by_hand)
{
    DriveTrainDef def = engine();
    def.shifts_itself = false;
    // A heavy engine never quite gets to its idle turns, and keeps them all the same.
    def.turns_gain = def.turns_lose = 0.1f;
    for (const float pedal : {1.f, 0.4f})
    {
        DriveTrain train(def);
        train.shift_by(1);
        train.shift_by(1);
        CHECK(train.gear() == 3);
        train.shift_by(1);
        CHECK(train.gear() == 3, "there is no fourth one");
        train.start();
        Load wheels{train, 100000.f};
        wheels.run(Way::None, 0.f, 2.f);
        wheels.run(Way::Ahead, pedal, 4.f);
        CHECK(train.gear() == 3);
        CHECK(train.runs() == (pedal < 1.f), "the pedal at %.1f", pedal);
    }
}

// A key is read where it stands: in the section of the configs before the model's, and nowhere when neither has it.
TEST(vehicles, a_vehicle_is_written_of_in_two_places)
{
    tests::set_settings("[plain_car]\n"
                        "[truck]\nchassis = truck_chassis\n"
                        "[truck_chassis]\ndoors = door_left\ncamera_pos = 0, 1.5, 0.5\n"
                        "[lost]\nchassis = nowhere\n");
    Skeleton model;
    model.user_data("[car_definition]\r\n"
                    "doors = door_1, door_2\r\n"
                    "exhausts = pipe\r\n"
                    "time_to_explosion = 30\r\n");

    const VehicleText plain(*pSettings, "plain_car", model.LL_UserData());
    CHECK(plain.first().config == model.LL_UserData() && plain.first().section == "car_definition");
    CHECK(!xr_strcmp(plain.read<pcstr>("doors", ""), "door_1,door_2"));
    CHECK_NEAR(plain.read("time_to_explosion", 120.f), 30.f, 1e-6f);
    CHECK(!plain.of("camera_pos").config);

    const VehicleText truck(*pSettings, "truck", model.LL_UserData());
    CHECK(truck.first().config == pSettings && truck.first().section == "truck_chassis");
    CHECK(!xr_strcmp(truck.read<pcstr>("doors", ""), "door_left"));
    CHECK(!xr_strcmp(truck.read<pcstr>("exhausts", ""), "pipe"));
    CHECK_NEAR(truck.read("camera_pos", Fvector{}).y, 1.5f, 1e-6f);

    // The model has no user data, and the section of the configs is not there: everything is as if it were not said.
    CHECK_NEAR(VehicleText(*pSettings, "truck", nullptr).read("time_to_explosion", 120.f), 120.f, 1e-6f);
    const VehicleText lost(*pSettings, "lost", nullptr);
    CHECK(lost.first().section == "nowhere" && !lost.of("doors").config);
    CHECK(!VehicleText(*pSettings, "plain_car", nullptr).first().config);
}

// A turret is made of three bones and a gun; with one of them missing there is no turret, and no stop.
TEST(vehicles, a_section_says_what_a_turret_is)
{
    load_materials();
    tests::set_settings("[pkt]\nammo_class = ammo_7_62\n"
                        "[lantern]\n"
                        "[roof]\nwpn_section = pkt\nrotate_x_bone = barrel\nrotate_y_bone = tower\nfire_bone = muzzle\n"
                        "max_gun_speed = 2\n"
                        "[bare]\nwpn_section = pkt\nrotate_y_bone = tower\nfire_bone = muzzle\n"
                        "[lit]\nwpn_section = lantern\nrotate_x_bone = barrel\nrotate_y_bone = tower\nfire_bone = muzzle\n");
    Skeleton model;
    model.add("body", -1, vec(0.f, 0.f, 0.f), 1000.f, mCarBody);
    model.add("tower", 0, vec(0.f, 1.f, 0.f), 50.f, mCarBody);
    model.add("barrel", 1, vec(0.f, 0.f, 0.f), 10.f, mCarBody);
    model.add("muzzle", 2, vec(0.f, 0.f, 1.f), 1.f, mCarBody);

    const std::optional<TurretDef> roof = TurretDef::read(*pSettings, "roof", model);
    CHECK(bool(roof));
    if (roof)
    {
        CHECK(roof->gun == "pkt");
        CHECK(roof->bones.heading == 1 && roof->bones.pitch == 2 && roof->bones.muzzle == 3);
        CHECK_NEAR(roof->slew.slowest, 0.5f, 1e-6f);
        CHECK_NEAR(roof->slew.fastest, 2.f, 1e-6f);
    }
    CHECK(!TurretDef::read(*pSettings, "bare", model));
    CHECK(!TurretDef::read(*pSettings, "lit", model));
    CHECK(!TurretDef::read(*pSettings, "nowhere", model));
}

TEST(vehicles, a_section_says_what_it_stands_on)
{
    load_materials();
    Skeleton model;
    model.add("body", -1, vec(0.f, 0.f, 0.f), 1000.f, mCarBody);
    for (const pcstr name : {"steer", "fl", "fr", "ml", "mr", "bl", "br"})
        model.add(name, 0, vec(0.f, 0.f, 0.f), 20.f, mCarWheel);
    model.user_data("[car_definition]\r\n"
                    "driving_wheels = bl, br\r\n"
                    "steering_wheels = fl, fr\r\n"
                    "breaking_wheels = fl, fr, bl, br\r\n"
                    "wheels = ml, mr, gone\r\n"
                    "steer = steer\r\n"
                    "engine_power = 100\r\n"
                    "max_engine_rpm = 6000\r\n"
                    "idling_engine_rpm = 800\r\n"
                    "max_power_rpm = 5000\r\n"
                    "max_torque_rpm = 3000\r\n"
                    "power_increment_factor = 0.3\r\n"
                    "fuel_tank = 50\r\n"
                    "fuel_consumption = 2\r\n"
                    "auto_transmission = off\r\n"
                    "main_gear_ratio = 4\r\n"
                    "break_torque = 0.02\r\n"
                    "reference_radius = 0.3\r\n"
                    "axle_friction = 7\r\n"
                    "steering_speed = 1.2\r\n"
                    "[transmission_gear_ratio]\r\n"
                    "R = 3, 0, 0\r\n"
                    "N1 = 3.5, 0, 5200\r\n"
                    "N2 = 2, 2500, 5500\r\n"
                    "[wheels_params]\r\n"
                    "friction_factor = 0.8\r\n"
                    "[bl]\r\n"
                    "break_torque = 0.01\r\n"
                    "hand_break_torque = 0.05\r\n"
                    "friction_factor = 1.1\r\n"
                    "[pushed]\r\n"
                    "wheels = fl, fr\r\n"
                    "[tracked]\r\n"
                    "driving_wheels = fl, fr\r\n"
                    "track_left = fl, ml, bl\r\n"
                    "track_right = fr, mr, br\r\n"
                    "track_torque = 9000\r\n");
    const CInifile& config = *model.LL_UserData();

    const ChassisDef car = ChassisDef::read(config, "car_definition", model);
    CHECK(car.wheels.size() == 6, "%zu wheels", car.wheels.size());
    u32 drive = 0, steer = 0, brake = 0;
    for (const ChassisDef::Wheel& wheel : car.wheels)
    {
        drive += wheel.drives;
        steer += wheel.steers;
        brake += wheel.brakes;
        const bool own = wheel.bone == model.LL_BoneID("bl");
        CHECK_NEAR(wheel.brake, own ? 1000.f : 2000.f, 0.1f, "bone %u", wheel.bone);
        CHECK_NEAR(wheel.hand_brake, own ? 5000.f : 2000.f, 0.1f, "bone %u", wheel.bone);
        CHECK_NEAR(wheel.grip, own ? 1.1f : 0.8f, 1e-4f, "bone %u", wheel.bone);
        CHECK(wheel.side == 0);
    }
    CHECK(drive == 2 && steer == 2 && brake == 4);
    CHECK(car.steering_wheel == model.LL_BoneID("steer"));
    CHECK(car.radius == 0.3f && car.friction == 7.f && car.steers_by == 1.2f && car.brakes_after == 1.f);

    CHECK(car.train.has_value());
    const DriveTrainDef& train = *car.train;
    CHECK_NEAR(train.power, 80000.f, 0.1f, "four fifths of it get to the wheels");
    CHECK_NEAR(train.tops, 6000.f * a_turn_a_minute, 0.01f);
    CHECK(train.power_gains == 0.3f && train.power_loses == 0.3f && train.turns_gain == 0.5f);
    CHECK(train.tank == 50.f && !train.shifts_itself && train.gears.size() == 3);
    CHECK_NEAR(train.burns, 0.00002f, 1e-9f);
    CHECK_NEAR(train.gears[0].ratio, -12.f, 1e-4f);
    CHECK_NEAR(train.gears[2].ratio, 8.f, 1e-4f);
    CHECK_NEAR(train.gears[2].down, 2500.f * a_turn_a_minute, 0.01f);

    const ChassisDef cart = ChassisDef::read(config, "pushed", model);
    CHECK(!cart.train && cart.wheels.size() == 2 && !cart.wheels[0].drives);

    const ChassisDef tractor = ChassisDef::read(config, "tracked", model);
    CHECK(tractor.wheels.size() == 6 && tractor.track_torque == 9000.f);
    int sides = 0;
    for (const ChassisDef::Wheel& wheel : tractor.wheels)
    {
        CHECK(wheel.side == 1 || wheel.side == -1);
        sides += wheel.side;
    }
    CHECK(sides == 0);
}
