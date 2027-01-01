// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/callback_names.h"

#include "xrScriptEngine/script_engine.hpp"

namespace
{
constexpr pcstr known_name = "actor_on_update"; // in the table of names whatever a mod did to it

// The table is an upvalue of the functions of axr_main; of a wrapper round one of them it is one level deeper. Looks in
// the function on the top of the stack, and puts the table there in its place.
bool find_names(lua_State* const L, const int deeper)
{
    const int function = lua_gettop(L);
    for (int i = 1; lua_getupvalue(L, function, i); ++i)
    {
        bool found = false;
        if (lua_istable(L, -1))
        {
            lua_pushstring(L, known_name);
            lua_rawget(L, -2);
            found = lua_istable(L, -1);
            lua_pop(L, 1);
        }
        else if (deeper && lua_isfunction(L, -1) && !lua_iscfunction(L, -1))
            found = find_names(L, deeper - 1);
        if (found)
        {
            lua_replace(L, function);
            lua_settop(L, function);
            return true;
        }
        lua_settop(L, function);
    }
    return false;
}
} // namespace

namespace CallbackNames
{
bool Push(lua_State* const L)
{
    const int top = lua_gettop(L);
    if (luaL_loadstring(L, "return axr_main and axr_main.callback_set") || lua_pcall(L, 0, 1, 0))
    {
        const pcstr error = lua_tostring(L, -1);
        Msg("! axr_main: %s", error ? error : "failed without a word");
    }
    else if (lua_isfunction(L, -1) && find_names(L, 2))
        return true;
    lua_settop(L, top);
    return false;
}

void Add(lua_State* const L, const int table, const pcstr name)
{
    lua_pushstring(L, name);
    lua_rawget(L, table);
    const bool known = !lua_isnil(L, -1);
    lua_pop(L, 1);
    if (known)
        return;
    lua_pushstring(L, name);
    lua_newtable(L);
    lua_rawset(L, table);
}
} // namespace CallbackNames
