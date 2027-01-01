// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What modules wish people would rather do for a time (xms.life.prefer): the list of it, each with an owner and an end.
// The life gets it as numbers before a step and weighs them with the rest (xrLife/Choice.cpp); no script is asked then.
#pragma once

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

constexpr double lightest = double(life::Wish::least) / life::whole, heaviest = double(life::Wish::most) / life::whole;
constexpr double longest = 30. * life::day;
constexpr size_t of_one = 16, of_all = 64; // wishes of an owner, and together

// Takes a wish in place of one of the same owner for the same. Its weight is brought within the bounds, its end within
// the longest time. Says why it is not taken; null when it is.
[[nodiscard]] pcstr Enter(xr_vector<Wish>& all, Wish wish, double now);
// Whether the owner had any.
bool Withdraw(xr_vector<Wish>& all, const xr_string& owner);
// For the life. A name its data do not have makes a wish mean nobody.
[[nodiscard]] xr_vector<life::Wish> Numbers(
    const xr_vector<Wish>& all, const life::Rules& rules, const life::Map& map, double now, life::Time moment);
} // namespace LifeWishes
