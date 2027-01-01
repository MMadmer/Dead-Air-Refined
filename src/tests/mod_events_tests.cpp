// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The events of mods: who hears what, in which order, and what a handler that fails or refuses does to the rest.
#include "Include/xrAPI/xrAPI.h"
#include "xrCore/xrCore.h"
#include "xrScriptEngine/script_engine.hpp"

#include "base/ModEvents.h"
#include "check.h"
#include "script/mod_events_script.h"

#include <string>
#include <thread>

namespace
{
const ModEvents::Event s_told{"tests_told"}, s_asked{"tests_asked"};

int native_log(lua_State* const L)
{
    lua_getglobal(L, "said");
    lua_pushvalue(L, 1);
    lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1);
    return 0;
}

// A state of Lua with the events alone, and the table of names that axr_main would have.
class Scripts
{
public:
    Scripts()
    {
        tests::start_file_system();
        tests::set_settings("[lua_scripting]\n");
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init([](lua_State*) {}, true);
        lua_State* const L = GEnv.ScriptEngine->lua();
        lua_register(L, "xms_native_log", &native_log);
        ModApi::events.bind(L);
        run(R"(
            xms, said, heard, intercepts = {}, {}, {}, { actor_on_update = {}, tests_told = {}, tests_asked = {} }
            function xms_native_callback_names() return intercepts end
            function note(...) heard[#heard + 1] = table.concat({ ... }, " ") end
            function RegisterScriptCallback(name, fn) if intercepts[name] then intercepts[name][fn] = true end end
            function SendScriptCallback(name, ...) for fn in pairs(intercepts[name] or {}) do fn(...) end end
        )");
        run(ModApi::events.lua);
    }
    ~Scripts() { xr_delete(GEnv.ScriptEngine); }

    void run(const char* const code) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        const int top = lua_gettop(L);
        CHECK(!luaL_dostring(L, code), "%s", lua_tostring(L, -1));
        lua_settop(L, top);
    }
    // What was heard since the last question.
    std::string heard() const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        CHECK(!luaL_dostring(L, "local all = table.concat(heard, '; ') heard = {} return all"));
        const std::string all = lua_tostring(L, -1) ? lua_tostring(L, -1) : "";
        lua_pop(L, 1);
        return all;
    }
    int lines() const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        CHECK(!luaL_dostring(L, "return #said"));
        const int count = int(lua_tointeger(L, -1));
        lua_pop(L, 1);
        return count;
    }
};
} // namespace

TEST(mod_events, nobody_listens_until_somebody_does)
{
    const Scripts scripts;
    CHECK(!s_told.heard());
    s_told.tell(1, "lost");
    scripts.run("handle = xms.events.on('tests_told', function(number, word) note('module', number, word) end)");
    CHECK(s_told.heard() && !s_asked.heard());
    s_told.tell(7, "word");
    CHECK(scripts.heard() == "module 7 word");
    scripts.run("handle.remove()");
    s_told.tell(8, "word");
    CHECK(scripts.heard().empty());
}

TEST(mod_events, a_classic_mod_hears_the_engine_too)
{
    const Scripts scripts;
    scripts.run("RegisterScriptCallback('tests_told', function(number) note('classic', number) end)");
    CHECK(s_told.heard());
    s_told.tell(3);
    CHECK(scripts.heard() == "classic 3");
}

TEST(mod_events, a_module_hears_the_scripts_of_the_game)
{
    const Scripts scripts;
    scripts.run(R"(
        xms.events.on("actor_on_update", function(number) note("module", number) end)
        SendScriptCallback("actor_on_update", 4)
        xms.events.on("declared_later", function() note("later") end)
        xms.events.declare("declared_later")
        SendScriptCallback("declared_later")
    )");
    const std::string heard = scripts.heard();
    CHECK(heard == "module 4; later", "%s", heard.c_str());
}

TEST(mod_events, in_order_and_one_that_fails_hurts_nobody)
{
    const Scripts scripts;
    scripts.run(R"(
        xms.events.on("tests_told", function() note("second") end)
        xms.events.on("tests_told", function() note("third") end, { priority = 5 })
        xms.events.on("tests_told", function() error("broken") end, { priority = -2 })
        xms.events.on("tests_told", function() note("first") end, { priority = -1 })
    )");
    const int before = scripts.lines();
    s_told.tell();
    s_told.tell();
    const std::string heard = scripts.heard();
    CHECK(heard == "first; second; third; first; second; third", "%s", heard.c_str());
    CHECK(scripts.lines() == before + 1, "a failure is said once");
}

TEST(mod_events, the_first_refusal_wins)
{
    const Scripts scripts;
    CHECK(s_asked.ask(1));
    scripts.run(R"(
        xms.events.on("tests_asked", function(number) note("asked") return number ~= 2 end)
        xms.events.on("tests_asked", function() note("after") end, { priority = 1 })
    )");
    CHECK(s_asked.ask(1));
    CHECK(!s_asked.ask(2));
    const std::string heard = scripts.heard();
    CHECK(heard == "asked; after; asked", "%s", heard.c_str());
}

TEST(mod_events, a_module_speaks_for_itself_alone)
{
    const Scripts scripts;
    scripts.run(R"(
        xms.events.on("my_mod.done", function(what) note(what) end)
        xms.events.on("my_mod.again", function() note("again") xms.events.send("my_mod.again") end)
        xms.events.on("tests_told", function() note("never") end)
        xms.events.send("my_mod.done", "done")
        xms.events.send("tests_told")
        xms.events.send("actor_on_update")
        assert(xms_native_events_to == nil)
    )");
    CHECK(scripts.heard() == "done");
    scripts.run("xms.events.send('my_mod.again') heard = { #heard }");
    CHECK(scripts.heard() == "8", "an event that sends itself is stopped");
}

TEST(mod_events, from_another_thread_at_the_end_of_the_frame)
{
    const Scripts scripts;
    scripts.run("xms.events.on('tests_told', function(number) note(number) end)");
    std::thread([] {
        s_told.tell(1); // not its thread
        ModEvents::Later([] { s_told.tell(2); });
    }).join();
    CHECK(scripts.heard().empty());
    ModEvents::Flush();
    CHECK(scripts.heard() == "2");
    ModEvents::Flush();
    CHECK(scripts.heard().empty());
}
