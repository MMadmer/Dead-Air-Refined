// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "run/mod_api.h"

#include "base/mod_shaders.h"
#include "base/mod_weather.h"
#include "interface/mod_item_menu.h"
#include "object/mod_visuals.h"
#include "player/named_boosters.h"
#include "player/QuickSlots.h"
#include "run/module_actions.h"
#include "script/mod_creatures_script.h"
#include "script/mod_events_script.h"
#include "script/object_scripts_script.h"
#include "script/mod_weapons_script.h"

#include "xrScriptEngine/script_engine.hpp"

#include <format>

namespace ModApi
{
namespace
{
// In this order: who tells an event or hears one stands after the events.
const Part* const parts[]{
    &events,
    &objects,
    &actions,
    &quick_slots,
    &weather,
    &shaders,
    &visuals,
    &creatures,
    &weapons,
    &bullets,
    &item_menu,
    &boosters,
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
