// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "run/life_lua.h"

namespace LifeLua
{
namespace
{
xr_set<xr_string> s_said;

void say_once(const pcstr function, const pcstr what)
{
    if (s_said.emplace(function).second)
        Msg("! [LIFE] %s: %s", function, what);
}
} // namespace

bool Open(lua_State* const L, const pcstr function)
{
    const pcstr dot = strchr(function, '.');
    R_ASSERT(dot);
    const xr_string script(function, dot);
    // The scripts of the game are namespaces that load when they are first named.
    lua_getglobal(L, script.c_str());
    if (lua_istable(L, -1))
        lua_getfield(L, -1, dot + 1);
    else
        lua_pushnil(L);
    lua_remove(L, -2);
    if (lua_isfunction(L, -1))
        return true;
    lua_pop(L, 1);
    say_once(function, "there is no such function");
    return false;
}

bool Call(lua_State* const L, const int arguments, const int results, const pcstr function)
{
    if (!lua_pcall(L, arguments, results, 0))
        return true;
    const pcstr error = lua_tostring(L, -1);
    say_once(function, error ? error : "failed without a word");
    lua_pop(L, 1);
    return false;
}

void Forget() { s_said.clear(); }
} // namespace LifeLua
