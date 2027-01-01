// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

struct lua_State;

// The table of names that RegisterScriptCallback knows: axr_main keeps it to itself, and a name that is not in it is silently
// dropped.
namespace CallbackNames
{
// Puts the table on the stack; false, with nothing put there, when the scripts have none that is known.
bool Push(lua_State* L);
// A name nobody has yet.
void Add(lua_State* L, int table, pcstr name);
} // namespace CallbackNames
