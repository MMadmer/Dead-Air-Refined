// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Those that are taken out of the world for good (safe_release_manager.script), over a small world of Lua: when the server
// object of one may go, and what the scripts keep of him until then.
#include "xrCore/stdafx.h"

#include "check.h"

#include <lua.hpp>

namespace
{
constexpr const char* engine_part = R"lua(
    function printf(...) error(string.format(...)) end
    function time_global() return 0 end
    function is_empty(t) return next(t) == nil end
    db = {storage = {}}
    entities, bodies = {}, {} -- of the server and of the level
    level = {
        object_by_id = function(id) return bodies[id] and not bodies[id].told and bodies[id] or nil end,
        object_remains = function(id) return bodies[id] ~= nil end,
    }
    local sim = {}
    function sim:object(id) return entities[id] end
    function sim:set_switch_online() end
    function sim:set_switch_offline() end
    function sim:release(entity) entities[entity.id] = nil end
    function alife() return sim end

    safe_release_manager = setmetatable({}, {__index = _G})
    setfenv(assert(loadfile((...))), safe_release_manager)()

    function person(id)
        local entity = {id = id, online = true}
        function entity:name() return "stalker" .. id end
        function entity:clsid() return 1 end
        function entity:switch_offline()
            self.online = false
            bodies[id].told = true
        end
        entities[id], bodies[id], db.storage[id] = entity, {}, {}
        return entity
    end
)lua";
} // namespace

TEST(release_script, who_is_still_to_go_keeps_his_storage)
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
        "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/safe_release_manager.script");
    run(R"(
        local pass = safe_release_manager.execute_destroy_callback
        check(safe_release_manager.release(person(7)), "he is asked to go")
        pass()
        check(bodies[7].told, "he is told to go")
        for _ = 1, 3 do pass() end
        check(entities[7] and db.storage[7], "his binder says goodbye with both of them there")
        bodies[7] = nil
        pass()
        check(not entities[7] and not db.storage[7], "and then nothing is left of him")
        check(safe_release_manager.pending_count() == 0, "nobody waits")
    )", "");
    lua_close(state);
}
