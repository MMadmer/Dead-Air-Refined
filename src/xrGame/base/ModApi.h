// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

struct lua_State;

// What a part of the game gives the scripts of modules in the table `xms`. The part has one of these beside its own code, in its
// own layer, and a row in run/mod_api.cpp.
namespace ModApi
{
struct Part
{
    pcstr name;                  // "events" is xms.events
    void (*bind)(lua_State*);    // its functions, as xms_native_<...>; may be null
    pcstr lua;                   // runs once in every state of Lua, in the order of the rows; a failure ends this part alone
};
} // namespace ModApi
