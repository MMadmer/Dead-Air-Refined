// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the members of a pack pass their time.
#pragma once

#include "xrCore/Tuning.h"

struct PackLife
{
    u32 corpse_use_timeout, min_sleep_time, min_life_time, drive_out_time, favourite_chance;
    Ivector2 move_dist;
    u32 sniffed_at_least, night_begins, night_ends;
    s32 sniffs_more, wakes_more, sleeps_more;
    void Read(const Tuning::Section& in)
    {
        in(corpse_use_timeout, "corpse_use_timeout");
        in(min_sleep_time, "min_sleep_time");
        in(min_life_time, "min_life_time");
        in(drive_out_time, "drive_out_time");
        in(favourite_chance, "favourite_chance");
        in(move_dist, "move_dist", 0, 1000);
        in(sniffed_at_least, "sniffed_at_least");
        in(sniffs_more, "sniffs_more");
        in(night_begins, "night_begins");
        in(night_ends, "night_ends");
        in(wakes_more, "wakes_more");
        in(sleeps_more, "sleeps_more");
    }
};
inline const Tuning::Table<PackLife> g_pack_life{"engine_pack_life"};
