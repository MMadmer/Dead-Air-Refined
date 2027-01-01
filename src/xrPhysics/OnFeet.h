// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body on its feet goes (configs\engine\on_feet.ltx): what more than one file of the character asks.
#pragma once

#include "xrCore/Tuning.h"

struct OnFeet
{
    float mass, speed, jump, keeps_apart, trunk;
    Fvector2 still; // m and m/s, by which it gets on in a step
    float asleep;
    u32 blow_steps;
    Fvector2 trembles; // of the way and of the strength
    shared_str slippery;
    float least_blow;

    void Read(const Tuning::Section& in)
    {
        in(mass, "mass", 0.001f);
        in(speed, "speed", 0.f);
        in(jump, "jump", 0.f);
        in(keeps_apart, "keeps_apart", 0.f);
        in(trunk, "trunk", 0.01f, 1.f);
        in(still, "still");
        in(asleep, "asleep", 0.f);
        in(blow_steps, "blow_steps");
        in(trembles, "trembles");
        in(slippery, "slippery");
        in(least_blow, "least_blow", 0.f);
    }
};
inline const Tuning::Table<OnFeet> g_on_feet{"engine_on_feet"};

// By the cosine of the slope.
struct OnFeetSlopes
{
    float climbs, firm, lands, jumps, wall;

    void Read(const Tuning::Section& in)
    {
        in(climbs, "climbs", 0.001f, 1.f);
        in(firm, "firm", 0.f, 1.f);
        in(lands, "lands", 0.f, 1.f);
        in(jumps, "jumps", 0.f, 1.f);
        in(wall, "wall", 0.f, 1.f);
    }
};
inline const Tuning::Table<OnFeetSlopes> g_on_feet_slopes{"engine_on_feet_slopes"};

struct OnFeetSteps
{
    float highest, highest_loose, room, shown_climb;
    float over_edge, over_edge_share, behind_edge;
    float over_highest, over_drop, over_looks;

    void Read(const Tuning::Section& in)
    {
        in(highest, "highest", 0.f);
        in(highest_loose, "highest_loose", 0.f, highest);
        in(room, "room");
        in(shown_climb, "shown_climb", 0.f);
        in(over_edge, "over_edge", 0.001f);
        in(over_edge_share, "over_edge_share", 0.f, 1.f);
        in(behind_edge, "behind_edge", 0.f);
        in(over_highest, "over_highest", 0.f);
        in(over_drop, "over_drop", 0.f);
        in(over_looks, "over_looks", 0.01f);
    }
};
inline const Tuning::Table<OnFeetSteps> g_on_feet_steps{"engine_on_feet_steps"};

struct OnFeetJump
{
    float run_up, will, off_ladder, helped_way, pull, brake, player_share;

    void Read(const Tuning::Section& in)
    {
        in(run_up, "run_up");
        in(will, "will");
        in(off_ladder, "off_ladder");
        in(helped_way, "helped_way", 0.f);
        in(pull, "pull", 0.f);
        in(brake, "brake", 0.f);
        in(player_share, "player_share", 0.f);
    }
};
inline const Tuning::Table<OnFeetJump> g_on_feet_jump{"engine_on_feet_jump"};
