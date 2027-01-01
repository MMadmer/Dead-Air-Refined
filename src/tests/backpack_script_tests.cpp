// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The backpacks (bind_container.script) over a small world of Lua: each keeps its box while it is off the level, through a
// save and on another level, and one that is gone for good leaves nothing to the next of its name.
#include "xrCore/stdafx.h"

#include "check.h"

#include <lua.hpp>

namespace
{
constexpr const char* engine_part = R"lua(
    function printf(...) error(string.format(...)) end
    function class(name)
        _G[name] = {}
        return function() end
    end
    object_binder = setmetatable({}, {__index = function() return function() return true end end})
    utils = {vector_copy_by_val = function(v) return {x = v.x, y = v.y, z = v.z} end}
    level = {
        object_by_id = function() end,
        vertex_id = function() return 1 end,
        get_bounding_volume = function() return {min = {x = 0, y = 0, z = 0}} end,
    }
    actor_menu, events, callbacks, entities, released = {}, {}, {}, {}, {}
    db = {actor = {game_vertex_id = function() return here end}}
    here = 1 -- the level, and its only vertex
    function game_graph() return {vertex = function(_, id) return {level_id = function() return id end} end} end
    function TeleportObject(id, _, _, vertex) entities[id].m_game_vertex_id = vertex end
    function CreateTimeEvent(id, name, _, f, ...) events[id .. name] = {f, ...} end
    function RemoveTimeEvent(id, name) events[id .. name] = nil end
    function RegisterScriptCallback(name, f) callbacks[name] = f end
    function IsInvbox() return true end
    function alife_object(id) return entities[id] end
    function system_ini()
        return {
            r_float_ex = function() return 1 end,
            r_float = function() return 1 end,
            r_string = function() return "box" end,
        }
    end
    safe_release_manager = {release = function(box) released[box.id] = true end}

    local sim = {}
    function sim:object(id) return entities[id] end
    function sim:level_id() return here end
    function sim:actor() return {m_game_vertex_id = here} end
    function sim:set_switch_online() end
    function sim:set_switch_offline() end
    function sim:create(section, _, _, vertex)
        local entity = {id = #entities + 1, m_game_vertex_id = vertex, children_count = 0}
        entity.name = function() return section .. entity.id end
        function entity:clsid() return section end
        entities[entity.id] = entity
        return entity
    end
    function alife() return sim end
    function CSE_ALifeDynamicObject_on_unregister(id) told = id end

    function load_script(path)
        bind_container = setmetatable({}, {__index = _G})
        setfenv(assert(loadfile(path)), bind_container)()
        bind_container.on_game_start()
    end
    script = (...)
    load_script(script)

    function spawned(entity)
        local object = {}
        function object:id() return entity.id end
        function object:name() return entity.name() end
        function object:section() return "itm_backpack" end
        function object:set_weight() end
        local binder = setmetatable({object = object}, {__index = container_binder})
        binder:net_spawn(entity)
        return binder
    end
    function box_of(entity) return bind_container.containers[entity.id].id end
)lua";
} // namespace

TEST(backpack_script, a_backpack_keeps_its_box)
{
    lua_State* const state = luaL_newstate();
    luaL_openlibs(state);
    lua_pushcfunction(state, [](lua_State* L) {
        const bool ok = lua_toboolean(L, 1);
        CHECK(ok, "%s", lua_tostring(L, 2));
        return 0;
    });
    lua_setglobal(state, "check");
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
    run(engine_part, GRIZZLY_TESTS_FOLDER
        "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/bind_container.script");
    run(R"(
        local backpack = alife():create("itm_backpack", nil, nil, 1)
        local binder = spawned(backpack)
        check(not box_of(backpack), "a new one has no box")
        bind_container.access_inventory(binder.object)
        local box = box_of(backpack)
        check(box and entities[box], "it gets one when it is opened")
        entities[box].children_count = 2

        binder:net_destroy()
        check(not bind_container.containers[backpack.id], "off the level it is not among those on it")
        binder = spawned(backpack)
        check(box_of(backpack) == box, "back on the level it has the same box")

        local data = {}
        callbacks.save_state(data)
        check(data.dar_container_links[backpack.name()].box_id == box, "the save names the box")
        load_script(script)
        callbacks.load_state(data)
        here = 2
        binder = spawned(backpack)
        check(box_of(backpack) == box and entities[box].m_game_vertex_id == 2, "the box comes after it")

        binder:net_destroy()
        CSE_ALifeDynamicObject_on_unregister(backpack.id)
        check(told == backpack.id, "the game's own function is told too")
        spawned(backpack)
        check(not box_of(backpack), "the next one of its name has a box of its own")
    )", "");
    lua_close(state);
}
