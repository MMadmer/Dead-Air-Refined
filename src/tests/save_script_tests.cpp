// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The storage of the scripts, which the .scoc of a save is made of: what alife_storage_manager.script gives the engine
// at the moment of the save.
#include "xrCore/xrCore.h"

#include "check.h"

#include <lua.hpp>

extern "C" int luaopen_marshal(lua_State* state);

TEST(save_script, the_storage_is_cleaned_and_written_whole)
{
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    luaopen_marshal(L);
    lua_setglobal(L, "marshal");
    lua_pushliteral(L,
        GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/alife_storage_manager.script");
    lua_setglobal(L, "script_path");
    const bool failed = luaL_dostring(L, R"(
        USE_MARSHAL, GAME_VERSION = true, "a version"
        db = {storage = {}}
        function is_empty(value) return next(value) == nil end
        function SendScriptCallback() end
        function printf() end
        assert(loadfile(script_path))()

        local state = get_state()
        state.game_object[1] = {name = "empty"}
        state.game_object[2] = {name = "kept", list = {}, value = 1}
        state.game_object[3] = {name = "stored"}
        state.se_object[4] = {name = "corpse", se_loot = {}}
        db.storage[3] = {pstor = {key = true}, pstor_ctime = {}}
        local written = assert(CALifeStorageManager_capture_save("a_save.scop"))
        assert(written == marshal.encode(state), "the bytes of the state")
        assert(state.game_object[1] == nil and state.game_object[2].list == nil, "what is empty is not kept")
        assert(state.game_object[3].pstor_all.key and not state.game_object[3].pstor_ctime, "the storage of an object")
        assert(state.se_object[4].se_loot, "what a corpse holds is kept, empty or not")

        USE_MARSHAL = false
        assert(CALifeStorageManager_capture_save("a_save.scop") == nil, "nothing is written without marshal")
    )");
    CHECK(!failed, "%s", failed ? lua_tostring(L, -1) : "");
    lua_close(L);
}
