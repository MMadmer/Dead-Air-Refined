// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/vehicles/ChassisDef.h"

#include "Include/xrRender/Kinematics.h"
#include "object/vehicles/DriveTrain.h"

namespace
{
constexpr float engine_watts = 0.8f * 1000.f; // what the wheels get of a kilowatt
constexpr float brake_torque = 100000.f; // N m in what a section calls 1
constexpr float fuel_share = 1.f / 100000.f;
constexpr float a_turn_a_minute = PI_MUL_2 / 60.f; // rad/s

DriveTrainDef read_train(const CInifile& config, const pcstr section)
{
    const auto number = [&](const pcstr key) { return config.r_float(section, key); };
    const auto turns = [&](const pcstr key) { return config.r_float(section, key) * a_turn_a_minute; };
    const auto share = [&](const pcstr key, const float usual) {
        return config.read_if_exists<float>(section, key, usual);
    };

    DriveTrainDef train;
    train.power = number("engine_power") * engine_watts;
    train.tops = turns("max_engine_rpm");
    train.idles = turns("idling_engine_rpm");
    train.power_at = turns("max_power_rpm");
    train.torque_at = turns("max_torque_rpm");
    train.power_gains = share("power_increment_factor", train.power_gains);
    train.power_loses = share("power_decrement_factor", train.power_gains);
    train.turns_gain = share("rpm_increment_factor", train.turns_gain);
    train.turns_lose = share("rpm_decrement_factor", train.turns_gain);
    train.holds_back = share("power_neutral_factor", train.holds_back);
    train.tank = number("fuel_tank");
    train.burns = number("fuel_consumption") * fuel_share;
    train.shifts_itself = READ_IF_EXISTS(&config, r_bool, section, "auto_transmission", true);

    const pcstr gears = READ_IF_EXISTS(&config, r_string, section, "gears", "transmission_gear_ratio");
    const float main_ratio = number("main_gear_ratio");
    train.gears.push_back({.ratio = -config.r_fvector3(gears, "R").x * main_ratio});
    string32 name;
    for (int i = 1;; ++i)
    {
        xr_sprintf(name, "N%d", i);
        if (!config.line_exist(gears, name))
            break;
        const Fvector gear = config.r_fvector3(gears, name);
        train.gears.push_back({gear.x * main_ratio, gear.y * a_turn_a_minute, gear.z * a_turn_a_minute});
    }
    return train;
}
} // namespace

ChassisDef ChassisDef::read(const CInifile& config, const pcstr section, IKinematics& model)
{
    ChassisDef def;
    const auto number = [&](const pcstr key, const float usual) {
        return config.read_if_exists<float>(section, key, usual);
    };

    const float brake = number("break_torque", 0.f), hand_brake = number("hand_break_torque", brake);
    const auto add = [&](const u16 bone, const pcstr name) -> Wheel& {
        if (const auto known = std::ranges::find(def.wheels, bone, &Wheel::bone); known != def.wheels.end())
            return *known;
        // A wheel is described by a section of its own, by the one of all wheels or by that of the vehicle.
        const pcstr own = config.section_exist(name) ? name : section;
        const pcstr rubber = own == name ? name : config.section_exist("wheels_params") ? "wheels_params" : section;
        return def.wheels.emplace_back(Wheel{
            .bone = bone,
            .grip = config.read_if_exists<float>(rubber, "friction_factor", 1.f),
            .brake = brake_torque * config.read_if_exists<float>(own, "break_torque", brake),
            .hand_brake = brake_torque * config.read_if_exists<float>(own, "hand_break_torque", hand_brake),
        });
    };
    const auto each = [&](const pcstr key, auto&& tell) {
        if (!config.line_exist(section, key))
            return;
        const pcstr list = config.r_string(section, key);
        string128 name;
        for (int i = 0, count = _GetItemCount(list); i < count; ++i)
        {
            if (!_GetItem(list, i, name)[0])
                continue;
            const u16 bone = model.LL_BoneID(name);
            if (bone == BI_NONE)
                Msg("! [%s] %s: the model has no bone '%s'", section, key, name);
            else
                tell(add(bone, name));
        }
    };
    each("wheels", [](Wheel&) {});
    each("driving_wheels", [](Wheel& wheel) { wheel.drives = true; });
    each("steering_wheels", [](Wheel& wheel) { wheel.steers = true; });
    each("breaking_wheels", [](Wheel& wheel) { wheel.brakes = true; });
    each("track_left", [](Wheel& wheel) { wheel.side = -1; });
    each("track_right", [](Wheel& wheel) { wheel.side = 1; });

    if (config.line_exist(section, "engine_power"))
        def.train = read_train(config, section);
    def.radius = number("reference_radius", 0.f);
    def.friction = number("axle_friction", 0.f);
    def.steers_by = number("steering_speed", 1.f);
    def.brakes_after = number("break_time", def.brakes_after);
    def.track_torque = number("track_torque", 0.f);
    if (config.line_exist(section, "steer"))
        def.steering_wheel = model.LL_BoneID(config.r_string(section, "steer"));
    return def;
}
