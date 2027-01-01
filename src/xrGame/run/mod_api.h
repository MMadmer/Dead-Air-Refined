// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

struct lua_State;

namespace ModApi
{
// Every part of the game's (base/ModApi.h), into a new state of Lua: `xms` is there, and no script of a module has run.
void Enter(lua_State* L);
} // namespace ModApi
