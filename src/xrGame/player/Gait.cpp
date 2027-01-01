// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/Gait.h"

#include "base/actor_defs.h"
#include "player/PlayerData.h"
#include "player/PlayerMovement.h"

using namespace ACTOR_DEFS;

namespace
{
const Tuning::Table<GaitSpeeds> g_player_gait{"engine_player_gait"};

struct PlayerJumpData
{
    float written_for, full_run;

    void Read(const Tuning::Section& in)
    {
        in(written_for, "written_for", EPS);
        in(full_run, "full_run", EPS);
    }
};
const Tuning::Table<PlayerJumpData> g_player_jump{"engine_player_jump"};

struct GaitKey
{
    pcstr key;
    float GaitSpeeds::* number;
    bool divides{};
};

constexpr GaitKey gait_keys[]{{"sprint_weight_divisor", &GaitSpeeds::sprint_weight_divisor, true},
    {"sprint_weight_penalty_max", &GaitSpeeds::sprint_weight_penalty_max},
    {"sprint_gear_penalty_max", &GaitSpeeds::sprint_gear_penalty_max}, {"sprint_koef_min", &GaitSpeeds::sprint_min},
    {"overweight_slowdown_rate", &GaitSpeeds::overweight_rate}, {"overweight_slowdown_max", &GaitSpeeds::overweight_max},
    {"overweight_speed_min", &GaitSpeeds::overweight_pace_min}, {"jump_height_stand", &GaitSpeeds::jump_from_stand},
    {"jump_height_run", &GaitSpeeds::jump_on_run}, {"jump_height_load_loss", &GaitSpeeds::jump_load}};
} // namespace

const GaitSpeeds& GaitSpeeds::Usual() { return *g_player_gait; }

void GaitSpeeds::Read(const Tuning::Section& in)
{
    for (const GaitKey& one : gait_keys)
        in(this->*one.number, one.key, one.divides ? EPS : 0.f);
}

void GaitSpeeds::Load(pcstr section)
{
    *this = Usual();
    walk = pSettings->r_float(section, "walk_accel");
    walk_back = pSettings->r_float(section, "walk_back_coef");
    walk_strafe = READ_IF_EXISTS(pSettings, r_float, section, "walk_strafe_coef", walk_strafe);
    run = pSettings->r_float(section, "run_coef");
    run_back = pSettings->r_float(section, "run_back_coef");
    crouch = pSettings->r_float(section, "crouch_coef");
    climb = pSettings->r_float(section, "climb_coef");
    sprint = pSettings->r_float(section, "sprint_koef");
    jump = pSettings->r_float(section, "jump_speed");

    // The section is a mod's and is read again with every outfit: a value that makes no sense is left out.
    for (const GaitKey& one : gait_keys)
    {
        float& value = this->*one.number;
        const float read = READ_IF_EXISTS(pSettings, r_float, section, one.key, value);
        if (std::isfinite(read) && read >= 0.f && !(one.divides && fis_zero(read)))
            value = read;
    }

    const bool by_weapon = pSettings->line_exist(section, "sprint_weapon_koef");
    R_ASSERT3(by_weapon == !!pSettings->line_exist(section, "sprint_outfit_koef"),
        "Sprint gear coefficients must be defined together", section);
    if (!by_weapon)
        return;
    const SprintGear gear{
        pSettings->r_float(section, "sprint_weapon_koef"), pSettings->r_float(section, "sprint_outfit_koef")};
    R_ASSERT3(std::isfinite(gear.weapon) && gear.weapon >= 0.f, "Invalid sprint gear coefficient", "sprint_weapon_koef");
    R_ASSERT3(std::isfinite(gear.outfit) && gear.outfit >= 0.f, "Invalid sprint gear coefficient", "sprint_outfit_koef");
    sprint_gear = gear;
}

float GaitSpeeds::Share(u32 state, bool runs, const GaitLoad& load) const
{
    const float overweight =
        clampr((load.carried - load.carried_freely) * (load.carried_freely * overweight_rate), 0.f, overweight_max);

    float share;
    if (runs || (state & mcSprint))
    {
        share = std::lerp(state & mcBack ? run_back : run, overweight_pace_min, overweight);
        if (state & mcSprint)
            share = SprintShare(share, load);
    }
    else
    {
        if (state & mcBack)
            share = walk_back;
        else
            share = (state & (mcLStrafe | mcRStrafe)) && !(state & mcCrouch) ? walk_strafe : 1.f;
        share *= std::lerp(1.f, overweight_pace_min, overweight);
    }

    if (state & mcCrouch)
        share *= crouch;
    if (state & mcClimb)
        share *= climb;
    // Deep water slows, it is not a wall: that is the level's geometry.
    share *= std::lerp(1.f, load.water_pace, load.water);
    return share * load.backpack;
}

float GaitSpeeds::SprintShare(float run_share, const GaitLoad& load) const
{
    if (!sprint_gear)
        return run_share *
            _max(sprint - clampr(load.in_hands / sprint_weight_divisor, 0.f, sprint_weight_penalty_max), sprint_min);
    const float penalty = load.weapon * sprint_gear->weapon + load.outfit * sprint_gear->outfit;
    return _max(sprint - clampr(penalty, 0.f, sprint_gear_penalty_max), sprint_min);
}

float GaitSpeeds::JumpSpeed(float pace, float carried, float gravity) const
{
    const float height = std::lerp(jump_from_stand, jump_on_run, clampr(pace / g_player_jump->full_run, 0.f, 1.f));
    if (height < EPS)
        return jump;
    // So the height goes down with a load in the measurements: by the same share with every kilogram.
    const float left = std::pow(_max(1.f - jump_load, 0.1f), _max(carried, 0.f) / g_player->half_of_himself);
    return jump / g_player_jump->written_for * std::sqrt(2.f * gravity * height * left);
}

float GaitSpeeds::StickShare(float push, u32 state, bool aims) const
{
    if (push <= EPS || (state & mcSprint))
        return 1.f;
    const PlayerStickData& stick = *g_player_stick;
    if (state & (mcCrouch | mcClimb))
        return clampr(push * stick.crouched, stick.slowest_crouched, 1.f);
    if (push < stick.runs_from)
        return clampr(push / stick.runs_from, stick.slowest_walk, 1.f);
    if (!isActorAccelerated(state, aims))
        return 1.f;
    const float walks = run > EPS ? clampr(1.f / run, stick.slowest_run, 1.f) : 1.f;
    return std::lerp(walks, 1.f, clampr((push - stick.runs_from) / stick.runs_fully_over, 0.f, 1.f));
}
