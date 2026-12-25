// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/Gait.h"

#include "base/actor_defs.h"
#include "player/PlayerMovement.h"

using namespace ACTOR_DEFS;

void GaitSpeeds::Load(pcstr section)
{
    *this = {};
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
    const auto tune = [section](float& value, pcstr key, bool divides = false)
    {
        const float read = READ_IF_EXISTS(pSettings, r_float, section, key, value);
        if (std::isfinite(read) && read >= 0.f && !(divides && fis_zero(read)))
            value = read;
    };
    tune(sprint_weight_divisor, "sprint_weight_divisor", true);
    tune(sprint_weight_penalty_max, "sprint_weight_penalty_max");
    tune(sprint_gear_penalty_max, "sprint_gear_penalty_max");
    tune(sprint_min, "sprint_koef_min");
    tune(overweight_rate, "overweight_slowdown_rate");
    tune(overweight_max, "overweight_slowdown_max");
    tune(overweight_pace_min, "overweight_speed_min");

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

float GaitSpeeds::StickShare(float push, u32 state, bool aims) const
{
    if (push <= EPS || (state & mcSprint))
        return 1.f;
    if (state & (mcCrouch | mcClimb))
        return clampr(push * 1.1f, 0.3f, 1.f);
    if (push < 0.5f)
        return clampr(push * 2.f, 0.4f, 1.f);
    if (!isActorAccelerated(state, aims))
        return 1.f;
    const float walks = run > EPS ? clampr(1.f / run, 0.3f, 1.f) : 1.f;
    return std::lerp(walks, 1.f, clampr((push - 0.5f) / 0.45f, 0.f, 1.f));
}
