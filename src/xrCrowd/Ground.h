// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground a crowd stands on: from one node of the level's graph to the next, never off it.
#pragma once

#include "xrNav/Floor.h"

namespace crowd
{
struct Stand
{
    u32 node = Nav::Floor::None;
    Fvector place{};
    bool is_open = false; // he stands where he wanted to
};

// Where somebody comes who was in a node and wants to be at a place: along the edge of what can be walked on when the way is
// blocked. Without a node known it is the one under the place.
Stand stand(const Nav::Floor& floor, u32 node, const Fvector& place);

// Which way the ground of a node faces.
Fvector normal_at(const Nav::Floor& floor, u32 node, const Fvector& place);

// Whether one gets from a place in a node to another node in a straight line.
bool is_straight(const Nav::Floor& floor, u32 node, const Fvector& place, u32 there, const Fvector& to);
} // namespace crowd
