// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// A stalker in a smart cover (configs\engine\smart_cover.ltx). Times are in milliseconds, lengths in metres.
struct SmartCoverData
{
    float faces_loophole_within;
    u32 chosen_for;
    float looks_out_first;
    Ivector2 fires_for;
    int rounds_left;
    u32 rounds_to_look_out;
    u32 no_hit_for, rests_for;
    Ivector2 idle_rounds;
    float marks_ahead; // seconds
    float sees_from, node_above, checked_above, enters_on_level;
    u32 kept_for;

    void Read(const Tuning::Section& in)
    {
        in(faces_loophole_within, "faces_loophole_within");
        in(chosen_for, "chosen_for");
        in(looks_out_first, "looks_out_first");
        in(fires_for, "fires_for", 0, type_max<s32>);
        in(rounds_left, "rounds_left", 1);
        in(rounds_to_look_out, "rounds_to_look_out");
        in(no_hit_for, "no_hit_for");
        in(rests_for, "rests_for");
        in(idle_rounds, "idle_rounds", 1, type_max<s32>);
        in(marks_ahead, "marks_ahead");
        in(sees_from, "sees_from", EPS);
        in(node_above, "node_above");
        in(checked_above, "checked_above");
        in(enters_on_level, "enters_on_level");
        in(kept_for, "kept_for");
    }
};
inline const Tuning::Table<SmartCoverData> g_smart_cover{"engine_smart_cover"};
