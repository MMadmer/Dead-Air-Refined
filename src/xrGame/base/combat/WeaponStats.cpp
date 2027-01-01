// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/WeaponStats.h"

namespace combat
{
namespace
{
// configs\engine\weapons.ltx, as are the tables below.
struct RecoilRules
{
    float sure_share;

    void Read(const Tuning::Section& in) { in(sure_share, "sure_share"); }
};
const Tuning::Table<RecoilRules> g_recoil{"engine_weapon_recoil"};

struct Springs
{
    float slow, mainspring_fouled, mainspring_worn, return_fouled, return_worn;

    void Read(const Tuning::Section& in)
    {
        in(slow, "slow");
        in(mainspring_fouled, "mainspring_fouled");
        in(mainspring_worn, "mainspring_worn");
        in(return_fouled, "return_fouled");
        in(return_worn, "return_worn");
    }
};
const Tuning::Table<Springs> g_springs{"engine_weapon_springs"};

float interval_of(const float rounds_per_minute, pcstr section, pcstr key)
{
    R_ASSERT3(std::isfinite(rounds_per_minute) && rounds_per_minute >= 0.f, "Invalid shooting rate",
        make_string("%s[%s]=%g", key, section, rounds_per_minute).c_str());
    // Dead Air gives no rate to what is held like a weapon and does not shoot, a pair of binoculars.
    return rounds_per_minute > 0.f ? 60.f / rounds_per_minute : flt_max;
}

// The recoil by the keys that begin with `prefix`. Of an aimed weapon it is `plain` in all its keys leave out.
CameraRecoil read_recoil(const CInifile& ini, const pcstr section, const pcstr prefix, const CameraRecoil* plain)
{
    CameraRecoil recoil = plain ? *plain : CameraRecoil{};

    const auto angle = [&](float& value, const pcstr name, const bool required = true) {
        string64 key;
        strconcat(sizeof(key), key, prefix, name);
        if ((required && !plain) || ini.line_exist(section, key))
            value = deg2rad(ini.r_float(section, key));
    };
    const auto limit = [&](float& value, const pcstr name, const float least, const bool required = true) {
        angle(value, name, required);
        value = _abs(value);
        if (fis_zero(value))
            value = least;
    };

    limit(recoil.RelaxSpeed, "cam_relax_speed", EPS_L);
    if (!plain)
        recoil.RelaxSpeed_AI = recoil.RelaxSpeed;
    limit(recoil.RelaxSpeed_AI, "cam_relax_speed_ai", EPS_L, false);
    limit(recoil.MaxAngleVert, "cam_max_angle", EPS);
    limit(recoil.MaxAngleHorz, "cam_max_angle_horz", EPS);
    angle(recoil.StepAngleHorz, "cam_step_angle_horz");
    angle(recoil.Dispersion, "cam_dispersion");
    angle(recoil.DispersionInc, "cam_dispersion_inc", false);

    string64 key;
    strconcat(sizeof(key), key, prefix, "cam_dispersion_frac");
    recoil.DispersionFrac = _abs(ini.read_if_exists<float>(section, key, plain ? plain->DispersionFrac : g_recoil->sure_share));
    return recoil;
}

Misfire read_misfire(const CInifile& ini, const pcstr section)
{
    Misfire misfire;
    const pcstr curve[] = {"misfire_start_condition", "misfire_end_condition", "misfire_start_prob", "misfire_end_prob"};
    misfire.cubic = std::ranges::none_of(curve, [&](pcstr key) { return ini.line_exist(section, key); });
    if (misfire.cubic)
    {
        misfire.least_chance = ini.r_float(section, "misfire_probability");
        ini.read_if_exists(misfire.wear_chance, section, "misfire_condition_k");
        // Rough, for the indicators.
        misfire.start_condition = g_misfire->cubic_ceiling;
        misfire.start_chance = misfire.least_chance;
        misfire.end_chance = (misfire.least_chance + misfire.wear_chance) * g_misfire->cubic_shown;
    }
    else
    {
        misfire.start_condition = ini.r_float(section, "misfire_start_condition");
        misfire.end_condition = ini.r_float(section, "misfire_end_condition");
        misfire.start_chance = ini.r_float(section, "misfire_start_prob");
        misfire.end_chance = ini.r_float(section, "misfire_end_prob");
    }

    misfire.ceiling = ini.read_if_exists<float>(section, "misfire_condition_ceiling",
        ini.read_if_exists<float>("inventory", "misfire_condition_ceiling", g_misfire->ceiling));
    clamp(misfire.ceiling, 0.f, 1.f);
    return misfire;
}

using Stats = WeaponStats;
using Recoil = CameraRecoil;
using Value = StatChanges::Value;
using Unit = StatKey::Unit;
using Change = StatKey::Change;

template <auto... Path>
bool add(Stats& stats, const Value& value)
{
    (stats .* ... .* Path) += value.number;
    return true;
}

template <auto... Path>
bool set(Stats& stats, const Value& value)
{
    (stats .* ... .* Path) = value.number == 1.f;
    return true;
}

template <auto... Path>
float read_field(const Stats& stats)
{
    return float((stats .* ... .* Path));
}

template <auto... Path>
void write_field(Stats& stats, const float value)
{
    auto& field = (stats .* ... .* Path);
    if constexpr (std::same_as<std::remove_cvref_t<decltype(field)>, bool>)
        field = value != 0.f;
    else
        field = value;
}

// A number an upgrade adds to.
template <auto... Path>
constexpr StatKey amount(const pcstr name, const Unit unit = Unit::Number, const Change change = Change::Added)
{
    return {name, unit, add<Path...>, change, read_field<Path...>, write_field<Path...>};
}

template <auto... Path>
constexpr StatKey in_degrees(const pcstr name)
{
    return amount<Path...>(name, Unit::Degrees);
}

template <auto... Path>
constexpr StatKey yes_or_no(const pcstr name, const Unit unit)
{
    return {name, unit, set<Path...>, Change::Switch, read_field<Path...>, write_field<Path...>};
}

bool add_rounds(float& interval, const float rounds_per_minute)
{
    const float rate = 60.f / interval + rounds_per_minute;
    if (rate > 0.f)
        interval = 60.f / rate;
    return rate > 0.f;
}

// Nothing for what does not shoot.
template <float Stats::*Interval>
float read_rate(const Stats& stats)
{
    return stats.*Interval < flt_max ? 60.f / stats.*Interval : 0.f;
}

template <float Stats::*Interval>
void write_rate(Stats& stats, const float rounds_per_minute)
{
    stats.*Interval = 60.f / rounds_per_minute;
}

template <float Stats::*Interval>
constexpr StatKey rate_of_fire(const pcstr name)
{
    return {name, Unit::Rate, [](Stats& s, const Value& v) { return add_rounds(s.*Interval, v.number); },
        Change::Added, read_rate<Interval>, write_rate<Interval>};
}

constexpr StatKey keys[] = {
    {"ammo_mag_size", Unit::Number, [](Stats& s, const Value& v) { s.magazine += int(v.number); return true; },
        Change::Added, read_field<&Stats::magazine>, [](Stats& s, float value) { s.magazine = int(std::lround(value)); }},

    amount<&Stats::worn_dispersion>("fire_dispersion_condition_factor"),
    amount<&Stats::distance>("fire_distance"),
    in_degrees<&Stats::dispersion>("fire_dispersion_base"),

    yes_or_no<&Stats::recoil, &Recoil::ReturnMode>("cam_return", Unit::Number),
    yes_or_no<&Stats::recoil, &Recoil::StopReturn>("cam_return_stop", Unit::Number),
    in_degrees<&Stats::recoil, &Recoil::RelaxSpeed>("cam_relax_speed"),
    in_degrees<&Stats::recoil, &Recoil::RelaxSpeed_AI>("cam_relax_speed_ai"),
    in_degrees<&Stats::recoil, &Recoil::Dispersion>("cam_dispersion"),
    in_degrees<&Stats::recoil, &Recoil::DispersionInc>("cam_dispersion_inc"),
    amount<&Stats::recoil, &Recoil::DispersionFrac>("cam_dispersion_frac"),
    in_degrees<&Stats::recoil, &Recoil::MaxAngleVert>("cam_max_angle"),
    in_degrees<&Stats::recoil, &Recoil::MaxAngleHorz>("cam_max_angle_horz"),
    in_degrees<&Stats::recoil, &Recoil::StepAngleHorz>("cam_step_angle_horz"),

    in_degrees<&Stats::aimed_recoil, &Recoil::RelaxSpeed>("zoom_cam_relax_speed"),
    in_degrees<&Stats::aimed_recoil, &Recoil::RelaxSpeed_AI>("zoom_cam_relax_speed_ai"),
    in_degrees<&Stats::aimed_recoil, &Recoil::Dispersion>("zoom_cam_dispersion"),
    in_degrees<&Stats::aimed_recoil, &Recoil::DispersionInc>("zoom_cam_dispersion_inc"),
    amount<&Stats::aimed_recoil, &Recoil::DispersionFrac>("zoom_cam_dispersion_frac"),
    in_degrees<&Stats::aimed_recoil, &Recoil::MaxAngleVert>("zoom_cam_max_angle"),
    in_degrees<&Stats::aimed_recoil, &Recoil::MaxAngleHorz>("zoom_cam_max_angle_horz"),
    in_degrees<&Stats::aimed_recoil, &Recoil::StepAngleHorz>("zoom_cam_step_angle_horz"),

    amount<&Stats::unsteadiness, &Unsteadiness::standing>("PDM_disp_base"),
    amount<&Stats::unsteadiness, &Unsteadiness::moving>("PDM_disp_vel_factor"),
    amount<&Stats::unsteadiness, &Unsteadiness::accelerating>("PDM_disp_accel_factor"),
    amount<&Stats::unsteadiness, &Unsteadiness::crouching>("PDM_disp_crouch"),
    amount<&Stats::unsteadiness, &Unsteadiness::crouching_still>("PDM_disp_crouch_no_acc"),

    amount<&Stats::misfire, &Misfire::least_chance>("misfire_probability"),
    amount<&Stats::misfire, &Misfire::wear_chance>("misfire_condition_k"),
    amount<&Stats::misfire, &Misfire::start_condition>("misfire_start_condition"),
    amount<&Stats::misfire, &Misfire::end_condition>("misfire_end_condition"),
    amount<&Stats::misfire, &Misfire::start_chance>("misfire_start_prob"),
    amount<&Stats::misfire, &Misfire::end_chance>("misfire_end_prob"),
    amount<&Stats::wear>("condition_shot_dec"),
    amount<&Stats::burst_wear>("condition_queue_shot_dec"),

    yes_or_no<&Stats::zoom>("zoom_enabled", Unit::Flag),
    amount<&Stats::ironsight_zoom_change>("ironsight_zoom_factor", Unit::Number, Change::Extra),
    amount<&Stats::scope_zoom_change>("scope_zoom_factor", Unit::Number, Change::Extra),

    {"hit_power", Unit::Power, [](Stats& s, const Value& v) { s.hit_power = v.power; return true; },
        Change::Given, [](const Stats& s) { return s.hit_power[master]; }, [](Stats& s, float value) { s.hit_power.fill(value); }},
    // Known and of no effect: critical hits have no power of their own.
    {"hit_power_critical", Unit::Power, [](Stats&, const Value&) { return true; },
        Change::Given, nullptr, nullptr},
    amount<&Stats::hit_impulse>("hit_impulse"),
    amount<&Stats::bullet_speed>("bullet_speed"),
    yes_or_no<&Stats::aimed_shot>("use_aim_bullet", Unit::Flag),
    amount<&Stats::time_to_aim>("time_to_aim"),

    // The time between the actor's shots stays as much longer than the common one as it is; under a change for a while,
    // as many times longer.
    {"rpm", Unit::Rate,
        [](Stats& s, const Value& v) {
            float interval = s.interval;
            if (!add_rounds(interval, v.number))
                return false;
            const float actor_interval = s.actor_interval - s.interval + interval;
            if (actor_interval <= 0.f)
                return false;
            s.interval = interval;
            s.actor_interval = actor_interval;
            return true;
        },
        Change::Added, read_rate<&Stats::interval>,
        [](Stats& s, const float rounds_per_minute) {
            const float interval = 60.f / rounds_per_minute;
            if (s.interval < flt_max && s.actor_interval < flt_max)
                s.actor_interval *= interval / s.interval;
            s.interval = interval;
        }},
    rate_of_fire<&Stats::burst_interval>("rpm_mode_2"),
    rate_of_fire<&Stats::actor_interval>("rpm_actor"),
    {"base_dispersioned_bullets_count", Unit::Number,
        [](Stats& s, const Value& v) { s.steady_rounds = int(v.number); return true; }, Change::Given,
        read_field<&Stats::steady_rounds>, [](Stats& s, float value) { s.steady_rounds = int(std::lround(value)); }},

    amount<&Stats::launch_speed_change>("launch_speed", Unit::Number, Change::Extra),
};

struct ChangeLimits
{
    // By the place of a key in `keys`.
    std::array<Fvector2, std::size(keys)> of;

    void Read(const Tuning::Section& in)
    {
        for (size_t i = 0; i < of.size(); ++i)
        {
            const StatKey& key = keys[i];
            if (key.write && key.change != Change::Switch)
                in(of[i], key.name, key.unit == Unit::Rate ? EPS_L : -flt_max, flt_max);
        }
    }
};
const Tuning::Table<ChangeLimits> g_change_limits{"engine_weapon_change_limits"};
} // namespace

std::span<const StatKey> stat_keys() { return keys; }

Fvector2 StatKey::limits() const { return g_change_limits->of[size_t(this - keys)]; }

const StatKey* find_stat_key(const std::string_view name)
{
    const auto* const key = std::ranges::find_if(keys, [&](const StatKey& known) { return name == known.name; });
    return key != std::end(keys) ? key : nullptr;
}

float worn_interval(const float interval, const bool single, const u32 condition, const float play)
{
    const Springs& springs = *g_springs;
    if (interval >= springs.slow)
        return interval;

    // The mainspring fouled and worn, then the return spring, for which a single shot does not wait.
    float longer = 0.f;
    if (condition & (1u << 2))
        longer += springs.mainspring_fouled;
    if (condition & (1u << 3))
        longer += springs.mainspring_worn;
    if (!single && (condition & (1u << 4)))
        longer += springs.return_fouled;
    if (!single && (condition & (1u << 5)))
        longer += springs.return_worn;
    return std::min(interval * (1.f + longer * play), springs.slow);
}

HitPower read_hit_power(const pcstr list)
{
    HitPower power;
    string64 item;
    power.fill(float(atof(_GetItem(list, 0, item))));
    for (int i = 1, count = std::min(_GetItemCount(list), int(power.size())); i < count; ++i)
        power[master - i] = float(atof(_GetItem(list, i, item)));
    return power;
}

float Misfire::chance(const float condition) const
{
    if (condition > ceiling)
        return 0.f;
    if (cubic)
    {
        // Its own ceiling, for a weapon that is given none.
        if (condition > g_misfire->cubic_ceiling)
            return 0.f;
        return clampr(least_chance + powf(1.f - condition, 3.f) * wear_chance, 0.f, g_misfire->chance_most);
    }

    const float from = starts();
    const float to = ends();
    if (condition > from)
        return 0.f;
    if (condition < to)
        return end_chance;
    const float span = from == to ? from : from - to;
    return clampr(start_chance + (from - condition) * (end_chance - start_chance) / span, 0.f, g_misfire->chance_most);
}

void read_gun(WeaponStats& stats, const CInifile& ini, const pcstr section)
{
    stats.hit_power = read_hit_power(ini.r_string_wb(section, "hit_power").c_str());
    stats.hit_impulse = ini.r_float(section, "hit_impulse");
    stats.distance = ini.r_float(section, "fire_distance");
    stats.bullet_speed = ini.r_float(section, "bullet_speed");
    ini.read_if_exists(stats.air_resistance, section, "air_resistance_factor");
    stats.dispersion = deg2rad(ini.r_float(section, "fire_dispersion_base"));

    stats.aimed_shot = ini.r_bool(section, "use_aim_bullet");
    if (stats.aimed_shot)
        stats.time_to_aim = ini.r_float(section, "time_to_aim");

    const float rate = ini.r_float(section, "rpm");
    stats.interval = interval_of(rate, section, "rpm");
    stats.burst_interval = interval_of(ini.read_if_exists<float>(section, "rpm_mode_2", rate), section, "rpm_mode_2");
    stats.actor_interval = interval_of(ini.read_if_exists<float>(section, "rpm_actor", rate), section, "rpm_actor");
    ini.read_if_exists(stats.cycle_down, section, "cycle_down");
}

void read_weapon(WeaponStats& stats, const CInifile& ini, const pcstr section)
{
    stats.magazine = ini.r_s32(section, "ammo_mag_size");
    stats.steady_rounds = ini.read_if_exists<u8>(section, "base_dispersioned_bullets_count", 0);

    stats.recoil = read_recoil(ini, section, "", nullptr);
    stats.recoil.ReturnMode = ini.read_if_exists<u8>(section, "cam_return", 1) == 1;
    stats.recoil.StopReturn = ini.read_if_exists<u8>(section, "cam_return_stop", 0) == 1;
    stats.aimed_recoil = read_recoil(ini, section, "zoom_", &stats.recoil);

    ini.read_if_exists(stats.unsteadiness.standing, section, "PDM_disp_base");
    ini.read_if_exists(stats.unsteadiness.moving, section, "PDM_disp_vel_factor");
    ini.read_if_exists(stats.unsteadiness.accelerating, section, "PDM_disp_accel_factor");
    ini.read_if_exists(stats.unsteadiness.crouching, section, "PDM_disp_crouch");
    ini.read_if_exists(stats.unsteadiness.crouching_still, section, "PDM_disp_crouch_no_acc");

    stats.misfire = read_misfire(ini, section);
    stats.worn_dispersion = ini.r_float(section, "fire_dispersion_condition_factor");
    stats.wear = ini.r_float(section, "condition_shot_dec");
    stats.burst_wear = ini.read_if_exists<float>(section, "condition_queue_shot_dec", stats.wear);

    stats.zoom = ini.r_bool(section, "zoom_enabled");
}

StatChanges::StatChanges(const CInifile& ini, const pcstr section) : m_section(section)
{
    for (const StatKey& key : keys)
    {
        const pcstr text = ini.read_if_exists<pcstr>(section, key.name, nullptr);
        if (!text || !text[0])
            continue;

        Change& change = m_changes.emplace_back(&key);
        switch (key.unit)
        {
        case Unit::Number:
        case Unit::Rate: change.value.number = ini.r_float(section, key.name); break;
        case Unit::Degrees: change.value.number = deg2rad(ini.r_float(section, key.name)); break;
        case Unit::Flag: change.value.number = ini.r_bool(section, key.name) ? 1.f : 0.f; break;
        case Unit::Power: change.value.power = read_hit_power(ini.r_string_wb(section, key.name).c_str()); break;
        }
    }
}

void StatChanges::apply(WeaponStats& stats) const
{
    for (const auto& [key, value] : m_changes)
    {
        if (!key->apply(stats, value))
            Msg("! Upgrade [%s]: %s = %g would leave no rate of fire and is not taken", m_section.c_str(), key->name, value.number);
    }
}
} // namespace combat
