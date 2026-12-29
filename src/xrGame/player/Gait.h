// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How fast the player goes: what the section of an actor says of every gait, and what weighs on him.
#pragma once

#include "xrCore/xrCore.h"

#include <optional>

// What slows him down in this update. Weights are in kilograms.
struct GaitLoad
{
    float carried{};
    float carried_freely{};
    float in_hands{};
    float weapon{};
    float outfit{};
    float water{}; // 0 on dry land .. 1 where it slows the most
    float water_pace{1.f}; // what is left there
    float backpack{1.f}; // a share of the pace
};

// The keys of an actor's section; an outfit brings a section of its own. `walk` is an acceleration, which the movement
// control reads as ten times the speed; the others are shares of it.
struct GaitSpeeds
{
    struct SprintGear
    {
        float weapon{};
        float outfit{};
    };

    float walk{};
    float walk_back{};
    float walk_strafe{1.f};
    float run{2.f};
    float run_back{};
    float crouch{0.2f};
    float climb{1.f};
    // With the gear's own factors a share of the walk, without them, as old actors have it, of the run.
    float sprint{4.f};
    std::optional<SprintGear> sprint_gear;
    float jump{}; // metres a second
    // How far an ordinary man gets his feet off the ground from a stand and on the run, metres, with the `jump_speed` of Dead
    // Air; another one makes it more or less. Without them the jump is the speed alone.
    float jump_from_stand{0.35f};
    float jump_on_run{0.6f};
    float jump_load{0.25f}; // the share of it who carries half his own weight, 40 kg, has lost

    float sprint_weight_divisor{10.f};
    float sprint_weight_penalty_max{0.5f};
    float sprint_gear_penalty_max{1.5f};
    float sprint_min{0.3f};
    float overweight_rate{0.0015f};
    float overweight_max{1.f};
    float overweight_pace_min{0.3f};

    void Load(pcstr section);

    // Of `walk`. `state` is bits of EMoveCommand.
    float Share(u32 state, bool runs, const GaitLoad& load) const;
    // What he leaves the ground with, metres a second: `pace` on the level, `carried` in kilograms.
    float JumpSpeed(float pace, float carried, float gravity) const;
    // Of the gait he is in, for how far the stick is pushed.
    float StickShare(float push, u32 state, bool aims) const;

private:
    float SprintShare(float run_share, const GaitLoad& load) const;
};
