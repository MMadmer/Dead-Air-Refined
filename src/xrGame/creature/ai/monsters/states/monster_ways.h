// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How monsters go and hide.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterWays
{
    float close_cover_from;
    Fvector2 hides;
    float home_cover_from, hides_from, hides_search, cover_step, looks_ahead, comes_within;
    u32 begun_after, awaited;
    void Read(const Tuning::Section& in)
    {
        in(close_cover_from, "close_cover_from");
        in(hides, "hides", 0.f, 10000.f);
        in(home_cover_from, "home_cover_from");
        in(hides_from, "hides_from");
        in(hides_search, "hides_search");
        in(cover_step, "cover_step", 1.f, 180.f);
        in(looks_ahead, "looks_ahead");
        in(comes_within, "comes_within");
        in(begun_after, "begun_after");
        in(awaited, "awaited");
    }
};
inline const Tuning::Table<MonsterWays> g_monster_ways{"engine_monster_ways"};

// The covers of a way that asks for no others.
struct WayCovers
{
    Fvector2 cover_away;
    float cover_deviation, cover_radius;
    void Read(const Tuning::Section& in)
    {
        in(cover_away, "cover_away", 0.f, 10000.f);
        in(cover_deviation, "cover_deviation");
        in(cover_radius, "cover_radius");
    }
};
inline const Tuning::Table<WayCovers> g_way_covers{"engine_beast_usual_path"};
