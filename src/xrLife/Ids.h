// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Numbers.h"

namespace life
{
// A person for all time. An object's number belongs to his body and is handed out again.
using Serial = u32;
constexpr Serial nobody = 0;
constexpr Serial the_player = 1;

// Indices of the tables; a table never outgrows them (Limits).
using Index = u16;
constexpr Index none = 0xffff;
constexpr u8 none8 = 0xff;

namespace Limits
{
constexpr u32 communities = 64; // a mask of them is one word
constexpr u32 families = 48;
constexpr u32 steps = 4;    // of rank
constexpr u32 needs = 4;
constexpr u32 traits = 5;
constexpr u32 ties = 8;
constexpr u32 memories = 6;
constexpr u32 goods = 6;
constexpr u32 callings = 32;
constexpr u32 activities = 64;
constexpr u32 outings = 32;
constexpr u32 people = 16384;
constexpr u32 companies = 16384;
constexpr u32 places = 8192;
constexpr u32 entries = 16384; // of the journal
constexpr u32 sleeping = 512;  // records of what an absent module brought
constexpr u32 roles = 4;       // of a story
constexpr u32 talks = 64;      // that go on at once
constexpr u32 said = 512;      // lines of the air that are kept
} // namespace Limits

using Communities = u64; // a mask
constexpr Communities community_bit(const u8 community) { return community < 64 ? Communities(1) << community : 0; }
} // namespace life
