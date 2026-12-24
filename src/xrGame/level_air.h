// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air of the level that is up, for those who fly in it: a space for each size of body, made on the loaders' lane out
// of the level's collision as somebody looks into it, and the list of who is in the air.
#pragma once

#include "xrNav/AirSpace.h"

class CFlightRoute;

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
} // namespace LevelAir
