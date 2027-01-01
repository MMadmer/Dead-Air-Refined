// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sky and the pace of a surge and of a psi storm (dead_air_x64_storms.script), run over a small world of Lua: managers
// that do of their work what the script passes through, a clock with its held factors and one effect of the sky at a time.
#include "xrCore/stdafx.h"

#include "check.h"

#include <lua.hpp>

#include <string>

namespace
{
constexpr const char* world_of_the_script = R"lua(
    now, sky, usual = 0, 12, 4
    local holds, effect_length = {}, 2000
    playing = nil -- the name and the seconds left of the effect
    level = {
        sky_hours = function() return sky end,
        usual_time_factor = function() return usual end,
        get_time_factor = function() return #holds > 0 and holds[#holds].factor or usual end,
        is_wfx_playing = function() return playing ~= nil end,
        get_weather = function() return playing and playing.name or "clear" end,
        get_wfx_time = function() return playing and playing.left or 0 end,
        stop_weather_fx = function() playing = nil end,
    }
    function level.set_time_factor(factor)
        if #holds > 0 then holds[#holds].factor = factor else usual = factor end
    end
    function level.release_time_factor(who)
        for i = #holds, 1, -1 do
            if holds[i].who == who then table.remove(holds, i) end
        end
    end
    function level.hold_time_factor(who, factor)
        level.release_time_factor(who)
        holds[#holds + 1] = {who = who, factor = factor}
    end
    function level.start_weather_fx_from_time(name, left)
        if playing then return false end
        playing = {name = name, left = left}
        return true
    end
    function level.set_weather_fx(name) return level.start_weather_fx_from_time(name, effect_length) end
    function new_clock() holds, usual, playing = {}, 4, nil end

    local moment = {}
    moment.__index = moment
    function moment:diffSec(other) return self.at - other.at end
    local function at(seconds) return setmetatable({at = seconds}, moment) end
    game = {get_game_time = function() return at(now) end}

    local weather = {}
    level_weathers = {get_weather_manager = function() return weather end}

    -- A class whose members are seen by what was made of it before, properties among them.
    function property(get, set) return {get = get, set = set, is_property = true} end
    local function made_of(class)
        return setmetatable({}, {
            __index = function(self, key)
                local member = class[key]
                if type(member) == "table" and member.is_property then return member.get(self) end
                return member
            end,
            __newindex = function(self, key, value)
                local member = class[key]
                if type(member) == "table" and member.is_property then member.set(self, value) else rawset(self, key, value) end
            end})
    end

    local function manager_of(state, skip, finish)
        local class = {}
        function class:start(begun)
            self.game_time_factor = level.get_time_factor()
            self.inited_time, self.started = at(begun or now), true
            level.set_time_factor(10)
        end
        class[skip] = function(self)
            self.started = false
            level.set_time_factor(self.game_time_factor)
        end
        class[finish] = function(self)
            self.started = false
            if self.time_forwarded and weather.weather_fx then level.stop_weather_fx() end
            level.set_time_factor(self.game_time_factor)
        end
        local script = {manager = made_of(class)}
        function script.get() return script.manager end
        function script.save_state(data)
            local manager = script.manager
            data[state] = {started = manager.started, begun = manager.started and manager.inited_time.at,
                game_time_factor = manager.game_time_factor}
        end
        function script.load_state(data)
            local manager, saved = script.manager, data[state]
            manager.started, manager.inited_time = saved.started, saved.begun and at(saved.begun)
            manager.game_time_factor = saved.game_time_factor
            data[state] = nil
        end
        return script, class
    end
    surge_manager, surge_manager_class = manager_of("SurgeManager", "skip_surge", "end_surge")
    surge_manager.CSurgeManager, surge_manager.get_surge_manager = surge_manager_class, surge_manager.get
    psi_storm_manager, psi_storm_class = manager_of("PsiStormManager", "skip_psi_storm", "finish")
    psi_storm_manager.CPsiStormManager, psi_storm_manager.get_psi_storm_manager = psi_storm_class, psi_storm_manager.get
    surge, psi_storm = surge_manager.manager, psi_storm_manager.manager

    function printf(...) error(string.format(...)) end
    local script = setmetatable({}, {__index = _G})
    local chunk = assert(loadfile((...)))
    setfenv(chunk, script)
    chunk()
    script.on_game_start()

    function pace_is(factor, when)
        check(level.get_time_factor() == factor, when .. ": the pace is " .. level.get_time_factor())
    end
    function sky_is(name, left, when)
        check(playing ~= nil and playing.name == name and playing.left == left, string.format("%s: %s, %s left", when,
            level.get_weather(), level.get_wfx_time()))
    end
)lua";

void run(const char* chunk)
{
    lua_State* const state = luaL_newstate();
    luaL_openlibs(state);
    lua_pushcfunction(state, [](lua_State* L) {
        const bool ok = lua_toboolean(L, 1);
        CHECK(ok, "%s", lua_tostring(L, 2));
        return 0;
    });
    lua_setglobal(state, "check");

    const std::string script =
        GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/dead_air_x64_storms.script";
    int status = luaL_loadstring(state, world_of_the_script);
    if (!status)
    {
        lua_pushlstring(state, script.data(), script.size());
        status = lua_pcall(state, 1, 0, 0);
    }
    if (!status)
        status = luaL_loadstring(state, chunk);
    if (!status)
        status = lua_pcall(state, 0, 0, 0);
    const char* const text = status ? lua_tostring(state, -1) : nullptr;
    CHECK(!status, "%s", text ? text : "an error that is no text");
    lua_close(state);
}
} // namespace

TEST(storm_script, the_sky_stands_where_the_storm_does)
{
    run(R"(
        surge:start()
        now, sky = 10, 21.5
        level.set_weather_fx("fx_blowout_day")
        sky_is("fx_blowout_night", 2000, "a surge that begins at the dusk of the sky")

        -- A loaded game resumed the effect by a time of its own, and the manager asks for the night's.
        playing, now, sky = {name = "fx_blowout_day", left = 1900}, 500, 21.5
        level.set_weather_fx("fx_blowout_night")
        sky_is("fx_blowout_day", 1500, "a surge that goes on in a loaded game")

        now = 2100
        check(not level.set_weather_fx("fx_blowout_night") and not playing, "nothing is left of its sky")

        level.set_weather_fx("fx_of_a_story")
        sky_is("fx_of_a_story", 2000, "an effect that is no storm's")
        psi_storm:start(1900)
        level.set_weather_fx("fx_psi_storm_night")
        sky_is("fx_psi_storm_night", 1800, "a storm that began late, over the effect of a story")
    )");
}

TEST(storm_script, the_pace_is_let_go_with_the_storm)
{
    run(R"(
        psi_storm:start()
        pace_is(10, "a storm")
        surge:start()
        check(surge.game_time_factor == 4, "the pace to come back to is the usual one")
        psi_storm:skip_psi_storm()
        pace_is(10, "the surge goes on after the storm")
        usual = 6
        surge:end_surge()
        pace_is(6, "the usual pace was changed meanwhile")

        surge:start()
        local saved = {}
        surge_manager.save_state(saved)
        check(saved.SurgeManager.game_time_factor == 6, "the save keeps the usual pace as before")
        new_clock()
        surge.started = false
        surge_manager.load_state(saved)
        pace_is(10, "a surge that goes on in a loaded game")
        surge:end_surge()
        pace_is(4, "and ends in it")
    )");
}

TEST(storm_script, a_storm_the_time_was_led_over_takes_its_sky_along)
{
    run(R"(
        surge:start()
        level.set_weather_fx("fx_blowout_day")
        now, surge.time_forwarded = 7200, true
        surge:end_surge()
        check(not playing, "the sky of the surge ends with it")
        check(level_weathers.get_weather_manager().weather_fx == nil, "nothing is left to resume")

        psi_storm:start()
        level.set_weather_fx("fx_psi_storm_day")
        psi_storm:finish()
        check(playing ~= nil, "a storm that ends in its time leaves the end to the sky")
    )");
}
