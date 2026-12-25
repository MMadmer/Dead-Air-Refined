// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a pack orders itself: who leads, who stands how far, and which way each of those that attack one enemy comes at
// it. All of it follows from ids and places alone, whatever order the members joined in.
//
// The ways are shared out by roles, rows of words asked from the most important one down:
//
//     <name> = <priority>, <way>, <nearest|farthest>[, <how many>]
//
//     lead  = 900, front, nearest, 1
//     rear  = 800, behind, farthest, 1
//     flank = 0, ring, nearest
//
// A role without a number takes all that are left. The page for authors is docs/dead-air/MODDING.md, "The brain of a
// mutant".
#pragma once

#include "row_text.h"
#include "xrEngine/Feel_Touch.h"

namespace Pack
{
constexpr u16 no_id = u16(-1);

struct Body
{
    u16 id;
    bool alive;
    Fvector position;
};

// The way a member comes at the enemy, seen from the one that is nearest to it.
enum class Way : u8
{
    front, // as the nearest one does
    behind, // from the far side
    side, // across, from the side it stands on
    ring, // the next free step round the enemy on the side it stands on
};

struct Role
{
    shared_str name;
    s32 priority{};
    Way way{};
    bool farthest{};
    u32 count{}; // 0: all that are left
};

using Roles = RowText::Ranked<Role>;

// False with a sentence for the author of the row when it cannot be read.
bool read(const RowText::Row& row, Role& role, xr_string& mistake);

// Who leads: `named` while it lives, else the living one with the lowest id; no_id when none lives.
u16 leader_of(std::span<const Body> bodies, u16 named);

// From the nearest to the farthest, of two as far the lower id first.
void order_by_distance(std::span<Body> bodies, const Fvector& place);

struct Approach
{
    u16 id;
    const Role* role;
    Fvector direction; // the way it goes as it reaches the enemy
};

// Shares the ways to the enemy out between its attackers. Who gets no role is left out.
void share_approaches(
    std::span<Body> attackers, const Fvector& enemy, std::span<const Role> roles, xr_vector<Approach>& approaches);
} // namespace Pack
