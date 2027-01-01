// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of the player that several of his files read: configs\engine\player.ltx and player_view.ltx.
#pragma once

#include "xrCore/Tuning.h"

struct PlayerData
{
    shared_str figure, dosimeter;
    float half_of_himself, heaviest_load, power_unsuited;
    u32 longest_step;
    float grass_breadth, grass_press;
    float sight_fov, sight_range;
    u32 notices_every;
    float notices_from;
    float grenade_near, grenade_after, carried_light, in_zone;
    u32 touch_rest_taken, touch_rest_dropped;
    float drop_gathers, drop_speed, drop_down;
    u32 open_body_after;

    void Read(const Tuning::Section& in)
    {
        in(figure, "figure");
        in(dosimeter, "dosimeter");
        in(half_of_himself, "half_of_himself", EPS);
        in(heaviest_load, "heaviest_load", 0.f);
        in(power_unsuited, "power_unsuited", EPS);
        in(longest_step, "longest_step", 1);
        in(grass_breadth, "grass_breadth");
        in(grass_press, "grass_press");
        in(sight_fov, "sight_fov");
        in(sight_range, "sight_range");
        in(notices_every, "notices_every");
        in(notices_from, "notices_from", EPS);
        in(grenade_near, "grenade_near");
        in(grenade_after, "grenade_after");
        in(carried_light, "carried_light");
        in(in_zone, "in_zone");
        in(touch_rest_taken, "touch_rest_taken");
        in(touch_rest_dropped, "touch_rest_dropped");
        in(drop_gathers, "drop_gathers");
        in(drop_speed, "drop_speed");
        in(drop_down, "drop_down");
        in(open_body_after, "open_body_after");
    }
};
inline const Tuning::Table<PlayerData> g_player{"engine_player"};

struct PlayerViewData
{
    float without_health;
    Fvector2 fov_limits;
    float scope_fov, around;

    void Read(const Tuning::Section& in)
    {
        in(without_health, "without_health", EPS, 1.f);
        in(fov_limits, "fov_limits", 1.f, 179.f);
        in(scope_fov, "scope_fov");
        in(around, "around");
    }
    // Of the width of the view.
    float share_of(float health) const { return without_health + (1.f - without_health) * health; }
};
inline const Tuning::Table<PlayerViewData> g_player_view{"engine_player_view"};

// How far the stick is pushed, in shares of its way.
struct PlayerStickData
{
    float runs_from, runs_fully_over, slowest_walk, slowest_run, crouched, slowest_crouched, pedal_from;

    void Read(const Tuning::Section& in)
    {
        in(runs_from, "runs_from", EPS, 1.f);
        in(runs_fully_over, "runs_fully_over", EPS, 1.f);
        in(slowest_walk, "slowest_walk", 0.f, 1.f);
        in(slowest_run, "slowest_run", 0.f, 1.f);
        in(crouched, "crouched");
        in(slowest_crouched, "slowest_crouched", 0.f, 1.f);
        in(pedal_from, "pedal_from");
    }
};
inline const Tuning::Table<PlayerStickData> g_player_stick{"engine_player_stick"};

// The bones of his model.
struct PlayerBonesData
{
    shared_str pelvis, spine, spine1, spine2, neck, head, eye_left, eye_right, clavicle_left, clavicle_right, foot_left,
        foot_right;

    void Read(const Tuning::Section& in)
    {
        in(pelvis, "pelvis");
        in(spine, "spine");
        in(spine1, "spine1");
        in(spine2, "spine2");
        in(neck, "neck");
        in(head, "head");
        in(eye_left, "eye_left");
        in(eye_right, "eye_right");
        in(clavicle_left, "clavicle_left");
        in(clavicle_right, "clavicle_right");
        in(foot_left, "foot_left");
        in(foot_right, "foot_right");
    }
};
inline const Tuning::Table<PlayerBonesData> g_player_bones{"engine_player_bones"};

struct PlayerFallRollData
{
    shared_str sound, hands, motion;
    float behind, stands_in, looks_level_in;

    void Read(const Tuning::Section& in)
    {
        in(sound, "sound");
        in(hands, "hands");
        in(motion, "motion");
        in(behind, "behind", 0.f);
        in(stands_in, "stands_in");
        in(looks_level_in, "looks_level_in");
    }
};
inline const Tuning::Table<PlayerFallRollData> g_player_fall_roll{"engine_player_fall_roll"};

// The kinds of spots of the map.
struct PlayerMapData
{
    shared_str himself, pointer, shooter;

    void Read(const Tuning::Section& in)
    {
        in(himself, "himself");
        in(pointer, "pointer");
        in(shooter, "shooter");
    }
};
inline const Tuning::Table<PlayerMapData> g_player_map{"engine_player_map"};
