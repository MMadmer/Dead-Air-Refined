// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The clock of the Zone as the scripts of the game meet it (docs/dead-air/LIFE.md, 12 and 2): for
// src/xrGame/run/level_script.cpp.
#pragma once

#include "xrCore/xr_types.h"

struct lua_State;

namespace LifeZone
{
// The start of the game for the script that asks. While one of the functions of [life_zone] age_functions runs, up to
// four frames up the stack, it stands as far back as the Zone is old; for everybody else it is the true one.
[[nodiscard]] u64 StartSeen(lua_State* L);

// The clock is about to be moved forward: told before it moves, so that an emission the leap passes over is entered at
// the hour its manager will give it.
void Leaps(u64 milliseconds);
} // namespace LifeZone
