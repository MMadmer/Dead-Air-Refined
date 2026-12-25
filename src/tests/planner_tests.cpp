// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The action planner over evaluators of both kinds: which evaluators an update asks and in what order, what it makes of
// no answer, of an answer that is no boolean and of an error, and what it decides.

// The game's headers name their neighbours by the file alone.
#pragma include_alias("alife_space.h", "xrGame/base/alife_space.h")
#pragma include_alias("character_info_defs.h", "xrGame/base/character_info_defs.h")
#pragma include_alias("xrMessages.h", "xrGame/base/xrMessages.h")
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"
#include "Common/object_broker.h"

#include "xrScriptEngine/script_space.hpp"
#include "xrAICore/AISpaceBase.hpp"
#include "xrAICore/Navigation/graph_engine_space.h"
#include "xrGame/creature/script_action_planner_wrapper.h"
#include "xrGame/object/script_game_object.h"
#include "xrGame/script/script_property_evaluator_wrapper.h"
#include "xrScriptEngine/script_engine.hpp"

#include "check.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace
{
using GraphEngineSpace::CWorldProperty;
using GraphEngineSpace::CWorldState;

std::string g_asked;
std::vector<int> g_answers; // by evaluator: 0 false, 1 true; of scripts also 2 nil, 3 a number, 4 a string, 5 an error

int ask(int id)
{
    g_asked += " " + std::to_string(id);
    return g_answers[id];
}

struct NativeEvaluator final : CScriptPropertyEvaluator
{
    int id;
    explicit NativeEvaluator(int id_) : CScriptPropertyEvaluator(nullptr, "native"), id(id_) {}
    bool evaluate() override { return ask(id) == 1; }
};

struct Action final : CScriptActionBase
{
    int id;
    explicit Action(int id_) : CScriptActionBase(nullptr, "action"), id(id_) {}
    void setup(CScriptGameObject* object, CPropertyStorage* storage) override
    {
        m_object = object;
        m_storage = storage;
    }
    void initialize() override { g_asked += " +" + std::to_string(id); }
    void execute() override { g_asked += " !" + std::to_string(id); }
    void finalize() override { g_asked += " -" + std::to_string(id); }
};

constexpr const char* script = R"(
class "test_evaluator" (property_evaluator)
names = {}
function test_evaluator:__init(id) super(nil, names[id])
    self.id = id
end
local function answer(id)
    local kind = ask(id)
    if kind == 0 then return false elseif kind == 1 then return true end
    if kind == 2 then return nil elseif kind == 3 then return 0 end
    if kind == 4 then return "false" end
    error("evaluator failed")
end
function test_evaluator:evaluate() return answer(self.id) end
function add_script_evaluator(planner, id)
    names[id] = "script_" .. id
    planner:add_evaluator(id, test_evaluator(id))
end
class "bench_evaluator" (property_evaluator)
function bench_evaluator:__init(id) super(nil, "bench") self.id = id end
function bench_evaluator:evaluate() return self.id < 0 end
kept = {}
function make_bench(id) local e = bench_evaluator(id) kept[id] = e return e end
function ask_all(list)
    for i = 1, #list do if list[i]:evaluate() then return i end end
    return 0
end
)";

struct Space final : AISpaceBase
{
    Space() { Initialize(); }
};

// As the engine exports them, the members the scripts below use: the rest of its exports reads the game's configs.
void register_planner(lua_State* L)
{
    using namespace luabind;
    module(L)
    [
        class_<CPropertyStorage>("property_storage"),
        class_<CScriptPropertyEvaluator, no_bases, default_holder, CScriptPropertyEvaluatorWrapper>(
            "property_evaluator")
            .def(constructor<CScriptGameObject*, pcstr>())
            .def("setup", &CScriptPropertyEvaluator::setup, &CScriptPropertyEvaluatorWrapper::setup_static)
            .def("evaluate", &CScriptPropertyEvaluator::evaluate, &CScriptPropertyEvaluatorWrapper::evaluate_static),
        class_<CScriptActionPlanner>("action_planner")
            .def("add_evaluator", &CScriptActionPlanner::add_evaluator, policy::adopt<3>())
    ];
}

// The next one to need the file system starts it anew.
void close_files()
{
    FS._destroy();
    FS.m_Flags.set(CLocatorAPI::flReady, false);
}

// A script engine with no game behind it.
struct World
{
    int top{}; // of the Lua stack, before the test
    std::unique_ptr<CInifile> settings;
    std::unique_ptr<Space> space;

    World()
    {
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / "grizzly_tests_planner";
        std::filesystem::create_directories(folder / "gamedata" / "scripts");
        const std::string config = (folder / "fsgame.ltx").string(), root = folder.string() + "\\";
        std::ofstream(config, std::ios::binary)
            << "$app_data_root$ = false| false| " << root << "\r\n"
            << "$game_data$ = false| false| " << root << "| gamedata\\\r\n"
            << "$game_scripts$ = false| false| $game_data$| scripts\\| *.script\r\n"
            << "$logs$ = false| false| $app_data_root$| logs\\\r\n";
        close_files();
        FS._initialize(config.c_str());
        const std::string empty = (folder / "empty.ltx").string();
        std::ofstream(empty, std::ios::binary) << "\r\n";
        settings = std::make_unique<CInifile>(empty.c_str(), true, true, false);
        pSettingsGrizzly = settings.get();
        space = std::make_unique<Space>();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(&register_planner, false);
        lua_State* L = GEnv.ScriptEngine->lua();
        luabind::module(L)[luabind::def("ask", &ask)];
        const bool loaded = luaL_dostring(L, script) == 0;
        CHECK(loaded, "%s", loaded ? "" : lua_tostring(L, -1));
        top = lua_gettop(L);
    }

    ~World()
    {
        xr_delete(GEnv.ScriptEngine);
        space.reset();
        pSettingsGrizzly = nullptr;
        close_files();
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::temp_directory_path() / "grizzly_tests_planner", error);
    }
};

void on_log(void*, const char* line)
{
    if (strstr(line, "evaluator ["))
        g_asked += std::string(" <") + (strstr(line, "script_") ? strstr(line, "script_") : line) + ">";
}
} // namespace

TEST(planner, decisions_and_the_order_of_questions)
{
    World world;
    lua_State* L = GEnv.ScriptEngine->lua();
    const LogCallback previous = SetLogCB({&on_log, nullptr});
    tests::Random random;
    std::string text;
    for (int round = 0; round < 60; ++round)
    {
        CScriptActionPlanner planner;
        planner.setup(nullptr);
        const int evaluators = 4 + random.below(18), actions = 4 + random.below(14);
        std::vector<bool> scripted(evaluators);
        g_answers.assign(evaluators, 0);
        const unsigned share = random.below(5); // of 4: none are scripts, all of them, or a part
        for (int id = 0; id < evaluators; ++id)
        {
            scripted[id] = random.below(4) < share;
            if (scripted[id])
                luabind::call_function<void>(L, "add_script_evaluator", &planner, id);
            else
                planner.add_evaluator(id, xr_new<NativeEvaluator>(id));
        }
        // The last condition is the goal: some actions reach it, the others prepare them.
        const int goal = evaluators - 1;
        for (int id = 0; id < actions; ++id)
        {
            auto* action = xr_new<Action>(id);
            const int effect = id < 2 ? goal : random.below(goal);
            std::vector<bool> used(evaluators);
            for (int n = random.below(4) + (id == 0 ? 0 : 1); n > 0; --n)
            {
                const int condition = random.below(goal);
                if (condition == effect || used[condition])
                    continue;
                used[condition] = true;
                action->add_condition(CWorldProperty(condition, random.below(2) != 0));
            }
            action->add_effect(CWorldProperty(effect, id < 2 || random.below(2) != 0));
            planner.add_operator(id, action);
        }
        CWorldState target;
        target.add_condition(CWorldProperty(goal, true));
        planner.set_target_state(target);

        for (int step = 0; step < 40; ++step)
        {
            for (int change = random.below(3); change > 0; --change)
            {
                const int id = random.below(goal);
                g_answers[id] = random.below(scripted[id] && !random.below(3) ? 5 : 2);
            }
            // An evaluator of the running planner is replaced now and then, as the scripts do on a change of the logic.
            if (step % 13 == 12)
            {
                const int id = random.below(goal);
                planner.remove_evaluator(id);
                scripted[id] = random.below(2) != 0;
                g_answers[id] = 0;
                if (scripted[id])
                    luabind::call_function<void>(L, "add_script_evaluator", &planner, id);
                else
                    planner.add_evaluator(id, xr_new<NativeEvaluator>(id));
            }
            g_asked.clear();
            if (step % 7 == 6)
                g_asked += planner.actual() ? " actual;" : " stale;";
            planner.update();
            text += std::to_string(round) + "." + std::to_string(step) + ":" + g_asked + " =";
            for (const u32 id : planner.solution())
                text += " " + std::to_string(id);
            text += "\n";
        }
        planner.clear();
    }
    SetLogCB(previous);
    CHECK(lua_gettop(L) == world.top, "%d values are left on the stack", lua_gettop(L) - world.top);
    tests::golden("planner/decisions.txt", text);
}

TEST(planner_errors, a_failed_evaluator_is_a_no)
{
    // A script's error is only logged, as in a game that shows no dialogs.
    xrDebug::Finalize();
    xrDebug::Initialize("-silent_error_mode");
    {
        World world;
        lua_State* L = GEnv.ScriptEngine->lua();
        const LogCallback previous = SetLogCB({&on_log, nullptr});
        CScriptActionPlanner planner;
        planner.setup(nullptr);
        constexpr int count = 5;
        g_answers = {1, 5, 1, 5, 0};
        auto* action = xr_new<Action>(0);
        for (int id = 0; id < count; ++id)
        {
            luabind::call_function<void>(L, "add_script_evaluator", &planner, id);
            action->add_condition(CWorldProperty(id, id % 2 == 0 && id != 4));
        }
        action->add_effect(CWorldProperty(4, true));
        planner.add_operator(0, action);
        CWorldState target;
        target.add_condition(CWorldProperty(4, true));
        planner.set_target_state(target);
        for (int step = 0; step < 3; ++step)
        {
            planner.update();
            CHECK(planner.solution().size() == 1, "step %d: %zu actions", step, planner.solution().size());
        }
        g_asked.clear();
        CHECK(planner.actual());
        CHECK(std::ranges::count(g_asked, '<') == 2, "%s", g_asked.c_str());
        g_answers[3] = 1;
        CHECK(!planner.actual());
        planner.clear();
        SetLogCB(previous);
        CHECK(lua_gettop(L) == world.top, "%d values are left on the stack", lua_gettop(L) - world.top);
    }
    xrDebug::Finalize();
    xrDebug::Initialize("-nodialogs");
}

TEST(planner_bench, script_evaluators)
{
    World world;
    lua_State* L = GEnv.ScriptEngine->lua();
    constexpr int count = 12, rounds = 100000;
    CScriptPropertyEvaluator* evaluators[count];
    lua_createtable(L, count, 0);
    const int list = lua_gettop(L);
    for (int id = 0; id < count; ++id)
    {
        lua_getglobal(L, "make_bench");
        lua_pushinteger(L, id);
        lua_call(L, 1, 1);
        evaluators[id] = luabind::object_cast<CScriptPropertyEvaluator*>(luabind::object(luabind::from_stack(L, -1)));
        lua_rawseti(L, list, id + 1);
    }
    int answers = 0;
    {
        const tests::Stopwatch watch;
        for (int round = 0; round < rounds; ++round)
            for (CScriptPropertyEvaluator* evaluator : evaluators)
                answers += evaluator->evaluate();
        printf("    one call each: %.0f ns an evaluator\n", watch.ms() * 1e6 / (rounds * count));
    }
    {
        lua_getglobal(L, "ask_all");
        const int function = lua_gettop(L);
        const tests::Stopwatch watch;
        for (int round = 0; round < rounds; ++round)
        {
            lua_pushvalue(L, function);
            lua_pushvalue(L, list);
            answers += luabind::detail::pcall(L, 1, 1);
            answers += int(lua_tointeger(L, -1));
            lua_pop(L, 1);
        }
        printf("    one call for all: %.0f ns an evaluator\n", watch.ms() * 1e6 / (rounds * count));
    }
    CHECK(answers == 0);
    lua_settop(L, world.top);
}
