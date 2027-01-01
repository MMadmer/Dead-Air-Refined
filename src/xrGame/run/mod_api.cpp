// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "run/mod_api.h"

#include "script/mod_events_script.h"

#include "xrScriptEngine/script_engine.hpp"

#include <format>

namespace ModApi
{
namespace
{
// In this order: who tells an event or hears one stands after the events.
const Part* const parts[]{
    &events,
};
} // namespace

void Enter(lua_State* const L)
{
    const int top = lua_gettop(L);
    for (const Part* const part : parts)
    {
        if (part->bind)
            part->bind(L);
        const xr_string place(std::format("@xms.{}", part->name).c_str());
        if (part->lua && (luaL_loadbuffer(L, part->lua, xr_strlen(part->lua), place.c_str()) || lua_pcall(L, 0, 0, 0)))
            Msg("! XMS: xms.%s: %s", part->name, lua_tostring(L, -1));
        lua_settop(L, top);
    }
}
} // namespace ModApi
