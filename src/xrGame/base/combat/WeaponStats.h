// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers of a weapon: what its section says and what an upgrade changes of them, both read once. A weapon shoots by
// a copy of its own: the numbers of the section with the changes of its upgrades, in the order they were put on.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/Tuning.h"
#include "base/combat/CameraRecoil.h"

#include <array>
#include <span>

class CInifile;

namespace combat
{
// The power of a hit by the difficulty of the game, the novice's first.
using HitPower = std::array<float, 4>;
constexpr size_t master = 3;

// The master's number comes first in a list; a difficulty the list does not reach has the master's.
HitPower read_hit_power(pcstr list);

// How much of its user's unsteadiness a weapon takes over.
struct Unsteadiness
{
    float standing{1.f};
    float moving{1.f};
    float accelerating{1.f};
    float crouching{1.f};
    float crouching_still{1.f};
};

// configs\engine\weapons.ltx: of the misfires of every weapon and round.
struct MisfireRules
{
    float ceiling, cubic_ceiling, cubic_shown, chance_most;

    void Read(const Tuning::Section& in)
    {
        in(ceiling, "ceiling", 0.f, 1.f);
        in(cubic_ceiling, "cubic_ceiling", 0.f, 1.f);
        in(cubic_shown, "cubic_shown");
        in(chance_most, "chance_most", 0.f, 1.f);
    }
};
inline const Tuning::Table<MisfireRules> g_misfire{"engine_weapon_misfire"};

// The chance of a misfire by the condition of the weapon.
struct Misfire
{
    // Above it a weapon never misfires, whatever its curve asks for.
    float ceiling{1.f};

    // The curve goes from the chance at one condition to the chance at a worse one, and stays there.
    float start_condition{}, end_condition{};
    float start_chance{}, end_chance{};

    // The other curve: a chance that is always there and the one that grows with the cube of the wear.
    bool cubic{};
    float least_chance{}, wear_chance{1.f};

    float starts() const { return std::min(start_condition, ceiling); }
    float ends() const { return std::min(end_condition, starts()); }
    float chance(float condition) const;
};

struct WeaponStats
{
    HitPower hit_power{};
    float hit_impulse{};
    float distance{};
    float bullet_speed{};
    float air_resistance{1.f};
    float dispersion{};

    // A shot after so many seconds of rest is an aimed one.
    bool aimed_shot{};
    float time_to_aim{};

    // Seconds between two shots; flt_max for what does not shoot.
    float interval{flt_max};
    float burst_interval{flt_max};
    float actor_interval{flt_max};
    // The first rounds of a queue come at the rate of a burst.
    bool cycle_down{};

    int magazine{};
    // So many first rounds of a queue do not know the unsteadiness of the hands.
    int steady_rounds{};

    CameraRecoil recoil;
    CameraRecoil aimed_recoil;
    Unsteadiness unsteadiness;

    Misfire misfire;
    float worn_dispersion{};
    // The condition a single shot takes, and one of a queue.
    float wear{};
    float burst_wear{};

    bool zoom{};
    // What upgrades add to the zoom of the iron sight and of the scope.
    float ironsight_zoom_change{};
    float scope_zoom_change{};
    float launch_speed_change{};
};

// The pause after a shot by the springs of the weapon, whose faults are the bits of its `condition`. `play` is the
// luck of the shot, 0.5 to 2.5. A slow weapon does not feel its springs, and no pause grows past that of a slow one.
float worn_interval(float interval, bool single, u32 condition, float play);

// What every gun has, a mounted one too.
void read_gun(WeaponStats& stats, const CInifile& ini, pcstr section);
// What a weapon for the hands has besides.
void read_weapon(WeaponStats& stats, const CInifile& ini, pcstr section);

struct StatKey;

// What a section of an upgrade changes. An empty value of a key changes nothing.
class StatChanges
{
public:
    struct Value
    {
        float number{};
        HitPower power{};
    };

    StatChanges() = default;
    StatChanges(const CInifile& ini, pcstr section);

    bool empty() const { return m_changes.empty(); }
    void apply(WeaponStats& stats) const;

private:
    struct Change
    {
        const StatKey* key;
        Value value;
    };

    xr_vector<Change> m_changes;
    shared_str m_section;
};

// One of the numbers by the name a section has for it.
struct StatKey
{
    enum class Unit
    {
        Number,
        Rate, // rounds a minute
        Degrees,
        Flag,
        Power
    };
    // What a plain number is to one that is changed for a while (WeaponModifiers.h).
    enum class Change
    {
        Added,
        Given, // takes the place of the weapon's own
        Switch, // the same, a yes or a no
        Extra // what upgrades add to a number that is kept elsewhere: there is nothing to multiply
    };

    pcstr name;
    Unit unit;
    // Gives an upgrade's value to a weapon; false when the weapon would not work with it and stays as it was.
    bool (*apply)(WeaponStats&, const StatChanges::Value&);
    Change change;
    float (*read)(const WeaponStats&);
    void (*write)(WeaponStats&, float);

    // In the units of a section. Of the power it is the master's.
    float of(const WeaponStats& stats) const { return unit == Unit::Degrees ? rad2deg(read(stats)) : read(stats); }
    // Where a change for a while ends, in the same units. Of a number that is changed by an amount.
    Fvector2 limits() const;
    void give(WeaponStats& stats, float value) const { write(stats, unit == Unit::Degrees ? deg2rad(value) : value); }
};

std::span<const StatKey> stat_keys();
const StatKey* find_stat_key(std::string_view name);
} // namespace combat
