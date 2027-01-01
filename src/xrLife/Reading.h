// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Questions to a published state. All of them are free of side effects and may be asked on any thread.
#pragma once

#include "State.h"

namespace life::read
{
// Where a company is at a moment: on the stretch from `from` to `to`, `walked` of its `length` metres behind it. One
// that stays has `to` none.
struct Whereabouts
{
    Index from = none, to = none;
    float length = 0, walked = 0;
    float pace = 0; // metres in a second of the game
    Index place = none;
};
[[nodiscard]] Whereabouts where(const State& s, const Map& m, const Rules& r, Index company, Time at);
[[nodiscard]] Fvector position(const Map& m, const Whereabouts& w);

// The arithmetic of a way (LIFE.md, 9), one for the core that dates the next point and for whoever draws the company.
[[nodiscard]] u32 metres(const Map& m, Index from, Index to); // between two neighbours; 0 when they are none
[[nodiscard]] s32 pace(const State& s, const Rules& r, const Company& company); // thousandths of a metre in a second
[[nodiscard]] constexpr Time travel(const u32 length, const s32 speed)          // rounded up
{
    return speed > 0 ? Time((u64(length) * whole + u32(speed) - 1) / u32(speed)) : 0;
}

// A person: the entry of the text table that says what he is about, and what it speaks of.
struct Purpose
{
    u32 say = 0;         // Rules::texts
    Index place = none;  // where to
    u32 about = 0;
    u8 outing = none8, activity = none8;
    Reason reasons[3]{};
};
[[nodiscard]] Purpose purpose(const State& s, const Rules& r, Index person);

// The entries a person tells of, the heaviest first; how many were written into `found`.
u32 stories(const State& s, Index person, std::span<u32> found);
// The value of a tie between two, 0 when they do not know each other.
[[nodiscard]] s32 tie(const State& s, Index person, Serial other);
[[nodiscard]] bool captive(const State& s, Serial person); // held by others, or led to where he will be

// Who leads a company, a person; none: of beasts nobody does.
[[nodiscard]] Index leader(const State& s, const Company& company);
[[nodiscard]] s32 tally(const Past& past, Tally which);

// Shares of places and people, for factions and counters.
struct Faction
{
    u32 people = 0, companies = 0, places = 0, bases = 0;
};
[[nodiscard]] Faction faction(const State& s, const Map& m, u8 community);

// The age of a region in thousandths of a day; region none: of the Zone.
[[nodiscard]] s32 age(const State& s, const Rules& r, Index region);
[[nodiscard]] s32 curve(const State& s, const Rules& r, u32 which);
// The calendar since the start of the game, in milliseconds.
[[nodiscard]] s64 calendar(const State& s, Time at);
[[nodiscard]] s32 fear(const State& s, const Rules& r, Index place, Time at);
[[nodiscard]] bool truce(const State& s, u32 a, u32 b, Time at);
// Between two factions; that of enemies never falls below their enmity.
[[nodiscard]] s32 tension(const State& s, const Rules& r, u8 a, u8 b, Time at);
} // namespace life::read
