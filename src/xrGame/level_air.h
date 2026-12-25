// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air of the level that is up, for those who fly in it: a space for each size of body, made on the loaders' lane out
// of the level's collision as somebody looks into it, the list of who is in the air, and the places to sit at.
#pragma once

#include "xrNav/AirSpace.h"
#include "xrEngine/Feel_Touch.h"

class CFlightRoute;

namespace XMS
{
struct LevelLink;
}

namespace LevelAir
{
// The space of a body. It lives as long as the level.
const Nav::AirSpace& of(const Nav::AirBody& body);
// The ground is another one there.
void changed(const Fbox& box);
// The frame's end, when nobody searches: what was asked for goes to the lane.
void update();
void unload();

void take_off(const CFlightRoute& flight);
void land(const CFlightRoute& flight);
std::span<const CFlightRoute* const> flights();

// Where one who flies may sit: a link of the kind takeoff that goes both ways, from the seat to the air before it.
struct Perch
{
    Fvector seat;
    Fvector air;
};
constexpr u32 NoPerch = u32(-1);
void set_perches(std::span<const XMS::LevelLink> links);
// A free one within so many metres, any of them by chance. It is its taker's until he leaves it.
u32 take_perch(const Fvector& about, float within);
const Perch& perch(u32 id);
void leave_perch(u32 id);
} // namespace LevelAir
