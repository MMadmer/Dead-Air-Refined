// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The surfaces of the level that is up, for those who climb them: a space for each size of body, made on the loaders' lane
// out of the level's collision as somebody looks for a way there.
#pragma once

#include "xrNav/SurfaceSpace.h"

namespace LevelSurfaces
{
// The space of a body, a ball of a radius. It lives as long as the level.
const Nav::SurfaceSpace& of(float radius);
// The ground is another one there.
void changed(const Fbox& box);
// The frame's end, when nobody searches: what was asked for goes to the lane.
void update();
void unload();
} // namespace LevelSurfaces
