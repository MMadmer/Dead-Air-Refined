// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the level that is up has room for vehicles: a space for each height of them, made on the loaders' lane out of the
// level's graph and its collision as somebody looks for a way there.
#pragma once

#include "xrNav/RoadSpace.h"

namespace Nav { struct RoadBody; }

namespace LevelRoads
{
// The space of a body. It lives as long as the level.
const Nav::RoadSpace& of(const Nav::RoadBody& body);
// The nodes there are others, by x and z.
void changed(const Fbox2& box);
// The frame's end, when nobody searches: what was asked for goes to the lane.
void update();
void unload();
} // namespace LevelRoads
