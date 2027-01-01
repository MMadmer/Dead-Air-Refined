// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pedals of a vehicle, its engine and its gearbox. None of them knows a body or a level: a step is told how fast the
// vehicle goes and its wheels turn, and answers what the wheels get.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"

// What stands for a line a section of a vehicle does not have (configs\engine\vehicles.ltx).
struct VehicleEngine
{
    float watts, brakes, fuel;
    float power_goes, turns_go, holds_back;
    float brakes_after, steers_by;

    void Read(const Tuning::Section& in)
    {
        in(watts, "watts");
        in(brakes, "brakes");
        in(fuel, "fuel");
        in(power_goes, "power_goes");
        in(turns_go, "turns_go");
        in(holds_back, "holds_back");
        in(brakes_after, "brakes_after");
        in(steers_by, "steers_by");
    }
};
inline const Tuning::Table<VehicleEngine> g_vehicle_engine{"engine_vehicle_engine"};

struct VehiclePedals
{
    float stands, rolls_away, slips_for, idle_kept, sets_off, hands_follow;

    void Read(const Tuning::Section& in)
    {
        in(stands, "stands");
        in(rolls_away, "rolls_away");
        in(slips_for, "slips_for");
        in(idle_kept, "idle_kept");
        in(sets_off, "sets_off");
        in(hands_follow, "hands_follow", 0.f, 1.f);
    }
};
inline const Tuning::Table<VehiclePedals> g_vehicle_pedals{"engine_vehicle_pedals"};

struct VehicleWheels
{
    float on_the_spot, most_steered, torn_off_spin, lies_over, presses;

    void Read(const Tuning::Section& in)
    {
        in(on_the_spot, "on_the_spot");
        in(most_steered, "most_steered", 1.f, 89.f);
        in(torn_off_spin, "torn_off_spin");
        in(lies_over, "lies_over");
        in(presses, "presses");
    }
};
inline const Tuning::Table<VehicleWheels> g_vehicle_wheels{"engine_vehicle_wheels"};

// The pedals as their driver means them: the one drives the vehicle ahead, the other brakes it and, once it stands,
// drives it back. What rolls away against the pedal it is driven by is braked by that one.
class Pedals
{
public:
    enum class Way : u8
    {
        None,
        Ahead,
        Back,
    };

    struct Meant
    {
        Way way{}; // it is driven
        float pedal{}; // by a pedal so far down
        float brakes{}; // 0..1 of what the brakes can do
    };

    // `takes`: the seconds until the brakes hold with all their force.
    explicit Pedals(const float takes) : m_takes(takes) {}

    // The speed is along the vehicle; `goes`: there is an engine to drive it with now.
    Meant step(float throttle, float brake, float speed, bool goes, float seconds);

private:
    float m_takes;
    float m_braked{}; // s
    Way m_way{};
};

struct GearDef
{
    float ratio{}; // of the turns of the engine to those of a wheel; below zero it drives back
    float down{}, up{}; // rad/s: a gearbox that shifts by itself leaves the gear below and above them
};

struct DriveTrainDef
{
    float power{}; // W, the most it gives
    float idles{}, tops{}; // turns, rad/s: those it keeps by itself, and the most it makes
    float power_at{}, torque_at{}; // the turns of the greatest power and of the greatest torque
    // The part of the way to where they belong that the power and the turns go in a hundredth of a second.
    float power_gains{g_vehicle_engine->power_goes}, power_loses{g_vehicle_engine->power_goes};
    float turns_gain{g_vehicle_engine->turns_go}, turns_lose{g_vehicle_engine->turns_go};
    float holds_back{g_vehicle_engine->holds_back}; // the share of its torque that slows the wheels while nobody asks it for any
    float tank{};
    float burns{}; // fuel for a radian of its turns
    bool shifts_itself{};
    xr_vector<GearDef> gears; // the first one drives back
};

class DriveTrain
{
public:
    // Of a wheel that turns `ratio` times slower than the engine does.
    struct Work
    {
        bool drives{};
        float rate{}, torque{}; // rad/s ahead, N m: what it is driven with
        float drag{}; // N m, against any turn, while it is not
    };

    explicit DriveTrain(DriveTrainDef def);

    // False: it runs, or there is nothing to burn.
    bool start();
    void stop();
    bool runs() const { return m_runs; }

    // `wheels`: how fast the driven ones turn, rad/s ahead.
    Work step(const Pedals::Meant& meant, float wheels, float seconds);

    u32 gear() const { return m_gear; }
    u32 shifts() const { return m_shifts; } // so many times it was shifted
    void shift(u32 gear);
    // To the next one of those that drive ahead, up or down.
    void shift_by(int gears);

    float turns() const { return m_turns; }
    void set_turns(const float turns) { m_turns = turns; }
    float power() const { return m_power; }
    float load() const; // the share of what it could give at its turns
    // The most a wheel gets in the lowest gear, N m.
    float strongest() const;
    // How fast the engine turns a wheel in this gear at the most, rad/s ahead.
    float fastest(u32 gear) const;

    float fuel() const { return float(m_fuel); }
    bool has_fuel() const { return m_fuel >= EPS; }
    void set_fuel(const float fuel) { m_fuel = fuel; }
    void add_fuel(float fuel); // within the tank

    DriveTrainDef& def() { return m_def; }
    const DriveTrainDef& def() const { return m_def; }

    float torque_at(float turns) const; // N m at the engine, all that is asked for
    float power_at(const float turns) const { return torque_at(turns) * turns; }

private:
    void set_off(Pedals::Way way);
    void burn(float seconds);
    void turn(float wheels, float seconds);

    DriveTrainDef m_def;
    float m_peak{}, m_width{}; // of the curve of the torque

    double m_fuel{}; // what a step burns is less than a float tells of a full tank
    float m_turns{}; // rad/s
    float m_power{}; // W
    float m_pedal{};
    float m_slipped{}; // s since it set off
    u32 m_gear{1};
    u32 m_shifts{};
    Pedals::Way m_way{}; // where it drives
    bool m_runs{};
    bool m_shifting{};
    bool m_slips{}; // the clutch does, and the engine keeps its idle turns
};
