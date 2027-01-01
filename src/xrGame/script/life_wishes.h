// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What modules wish people would rather do for a time (xms.life.prefer): the list of it, each with an owner and an end.
// The life gets it as numbers before a step and weighs them with the rest (xrLife/Choice.cpp); no script is asked then.
#pragma once

#include "xrCore/Tuning.h"
#include "xrLife/Amounts.h"
#include "xrLife/Map.h"
#include "xrLife/Rules.h"
#include "xrLife/State.h"

namespace LifeWishes
{
// In names, as a save keeps it: an index is good for one edition of the data only.
struct Wish
{
    xr_string module, owner; // `module` is the one the owner's name begins with, empty when it is none
    xr_string faction;       // whose people; empty everybody, or
    u32 company = 0;         // one squad, by its key
    xr_string outing, place; // empty: any
    double weight = 1.;
    double ends = 0.;        // seconds of the calendar of the game
};

inline double lightest() { return double(life::g_bounds->wish.x) / life::whole; }
inline double heaviest() { return double(life::g_bounds->wish.y) / life::whole; }

// configs\engine\life_scripts.ltx
struct Bounds
{
    u32 longest;        // days of the game
    u32 of_one, of_all; // wishes of an owner, and together

    void Read(const Tuning::Section& in)
    {
        in(longest, "longest", 0, life::never / 2 / life::day);
        in(of_one, "of_one");
        in(of_all, "of_all");
    }
};
inline const Tuning::Table<Bounds> g_bounds{"engine_life_wishes"};

inline double longest() { return double(g_bounds->longest) * life::day; } // seconds

// Takes a wish in place of one of the same owner for the same. Its weight is brought within the bounds, its end within
// the longest time. Says why it is not taken; nothing when it is.
[[nodiscard]] xr_string Enter(xr_vector<Wish>& all, Wish wish, double now);
// Whether the owner had any.
bool Withdraw(xr_vector<Wish>& all, const xr_string& owner);
// For the life. A name its data do not have makes a wish mean nobody.
[[nodiscard]] xr_vector<life::Wish> Numbers(
    const xr_vector<Wish>& all, const life::Rules& rules, const life::Map& map, double now, life::Time moment);
} // namespace LifeWishes
