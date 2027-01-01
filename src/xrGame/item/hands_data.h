// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of the first-person hands that more than one file asks for (docs/dead-air/DATA.md).
#pragma once

#include "xrCore/Tuning.h"

struct HandsData
{
    shared_str usual; // the section of the hands of one whose outfit names none
    shared_str first_motion, item_motion;
    u32 motion_variants;
    u32 missing_motion; // milliseconds
    float carry_time; // seconds in which the pose the hands were in goes over into a cycle that is carried

    void Read(const Tuning::Section& in)
    {
        in(usual, "usual");
        in(first_motion, "first_motion");
        in(item_motion, "item_motion");
        in(motion_variants, "motion_variants", 0, 1000);
        in(missing_motion, "missing_motion");
        in(carry_time, "carry_time", 0.f);
    }
};
inline const Tuning::Table<HandsData> g_hands_data{"engine_hands"};

// What a hud section does not say of how the hands come after the view, by the names it has there.
struct HandsFollowData
{
    float pitch_offset_forward;
    float inertion_origin_offset, inertion_origin_aim_offset;
    float inertion_tendto_speed, inertion_tendto_aim_speed;

    void Read(const Tuning::Section& in)
    {
        in(pitch_offset_forward, "pitch_offset_forward");
        in(inertion_origin_offset, "inertion_origin_offset");
        in(inertion_origin_aim_offset, "inertion_origin_aim_offset");
        in(inertion_tendto_speed, "inertion_tendto_speed");
        in(inertion_tendto_aim_speed, "inertion_tendto_aim_speed");
    }
};
inline const Tuning::Table<HandsFollowData> g_hands_follow_usual{"engine_hands_follow"};

struct HandsTunerData
{
    float position_step, rotation_step;

    void Read(const Tuning::Section& in)
    {
        in(position_step, "position_step");
        in(rotation_step, "rotation_step");
    }
};
inline const Tuning::Table<HandsTunerData> g_hands_tuner{"engine_hands_tuner"};
