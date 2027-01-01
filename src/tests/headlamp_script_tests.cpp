// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The switch of the headlamp (dead_air_x64_torch_battery.script), over a small world of Lua: itms_manager.Torch2 is what the
// torch itself answers, whoever put it out, and a flicker of a failing battery leaves the switch alone.
#include "xrCore/stdafx.h"

#include "check.h"
#include "engine_data.h"

#include <lua.hpp>

namespace
{
// The torch of the engine, and of the game's scripts what touches the switch.
constexpr const char* world = R"lua(
    torch = {on = false, dark = false}
    function torch:torch2_enabled() return self.on end
    function torch:enable_torch2(on) self.on, self.dark = on, false end
    function torch:torch2_set_dark(dark) self.dark = dark end
    function torch:torch_set_animation() end
    function torch:shines() return self.on and not self.dark end

    db = {actor = {object = function(_, section) return section == "device_torch" and torch or nil end}}
    callbacks = {}
    function RegisterScriptCallback(name, called) callbacks[name] = called end
    function time_global() return 0 end
    function system_ini() return {r_string = function(_, section, key) return shipped(section, key) end} end

    local function script(text)
        local scope = setmetatable({}, {__index = _G})
        setfenv(assert(loadstring(text)), scope)()
        return scope
    end

    itms_manager = script([[
        Torch2, TorchType = false, 0
        function press()
            Torch2 = not Torch2
            torch:enable_torch2(Torch2)
        end
    ]])
    xr_actor = script([[
        function UpdateTorch()
            if not failing then return end
            itms_manager.Torch2 = not itms_manager.Torch2
            torch:enable_torch2(itms_manager.Torch2)
        end
    ]])

    headlamp = setmetatable({}, {__index = _G})
    setfenv(assert(loadfile((...))), headlamp)()
    headlamp.on_game_start()
)lua";

constexpr const char* proof = R"lua(
    itms_manager.press()
    check(torch:shines() and itms_manager.Torch2 == true, "the key switches it on")

    torch:enable_torch2(false)
    check(itms_manager.Torch2 == false, "a battery that is empty puts it out for the scripts as well")
    itms_manager.press()
    check(torch:shines(), "one press lights it again")

    failing = true
    xr_actor.UpdateTorch()
    check(not torch:shines() and itms_manager.Torch2 == true, "a flicker darkens it, the switch stays on")
    xr_actor.UpdateTorch()
    check(torch:shines(), "and it burns again")

    xr_actor.UpdateTorch()
    itms_manager.press()
    check(itms_manager.Torch2 == false, "the key in a dark moment switches it off")
    xr_actor.UpdateTorch()
    check(not torch:shines() and itms_manager.Torch2 == false, "the end of the flicker does not light what is off")

    itms_manager.Other = 5
    check(rawget(itms_manager, "Other") == 5 and itms_manager.time_global() == 0, "every other name is as before")
    headlamp.on_game_start()
    itms_manager.Torch2 = true
    check(torch:shines(), "a second game in the same machine has the same switch")
)lua";
} // namespace

TEST(headlamp_script, the_torch_keeps_its_switch)
{
    lua_State* const state = luaL_newstate();
    luaL_openlibs(state);
    lua_pushcfunction(state, [](lua_State* L) {
        const bool ok = lua_toboolean(L, 1);
        CHECK(ok, "%s", lua_tostring(L, 2));
        return 0;
    });
    lua_setglobal(state, "check");
    lua_pushcfunction(state, [](lua_State* L) {
        lua_pushstring(L, tests::engine_data().r_string(luaL_checkstring(L, 1), luaL_checkstring(L, 2)));
        return 1;
    });
    lua_setglobal(state, "shipped");
    const auto run = [state](const char* chunk, const char* argument) {
        lua_settop(state, 0);
        int status = luaL_loadstring(state, chunk);
        if (!status)
        {
            lua_pushstring(state, argument);
            status = lua_pcall(state, 1, 0, 0);
        }
        const char* const text = status ? lua_tostring(state, -1) : nullptr;
        CHECK(!status, "%s", text ? text : "an error that is no text");
    };
    run(world, GRIZZLY_TESTS_FOLDER
        "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/dead_air_x64_torch_battery.script");
    run(proof, "");
    lua_close(state);
}
