// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What modules add to the player and his keys: the actions and the quick slots of a mod.ltx, whose keys they get, what the
// settings file keeps of them, and the numbers of the handling.
#include "xrEngine/stdafx.h"

#include "xrCore/xr_ini.h"
#include "xrEngine/AddedActions.h"
#include "xrEngine/KeptBindings.h"
#include "xrEngine/xr_input.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrXms/xms_core.h"

#include "base/tuned_number.h"
#include "check.h"
#include "console.h"
#include "player/FocusScore.h"
#include "player/QuickSlots.h"
#include "run/module_actions.h"

#include <string>

namespace
{
// A game with one module, and its actions among those of the game.
void start_game()
{
    [[maybe_unused]] static const bool once = [] {
        const std::filesystem::path module = tests::scratch_path() / "modules/qa_keys";
        std::filesystem::create_directories(module);
        std::ofstream(module / "mod.ltx", std::ios::binary) <<
            "[module]\nid = qa_keys\nname = Keys\nversion = 1\nmode = *\n"
            "[actions]\nlamp = qa_keys.on_lamp\nheld = qa_keys.on_held\nwrong = no function\n"
            "[action.lamp]\ncaption = The lamp\ngroup = Light\nkey = kF6\nkey_alt = kW\n"
            "[action.held]\nkey = kINSERT\nrelease = true\n"
            "[quick_slots]\ncount = 6\nkey_5 = kF7\ncount_of = 3\n";
        const std::filesystem::path configs = tests::scratch_path() / "gamedata/configs";
        std::filesystem::create_directories(configs);
        std::ofstream(configs / "default_controls.ltx", std::ios::binary) << "bind forward kW\r\n";
        pInput = xr_new<CInput>();
        tests::start_console();
        ModuleActions::Register();
        Console->Execute("default_controls");
        return true;
    }();
}

int key_of(const EGameActions action, const int place)
{
    const keyboard_key* const key = GetActionKey(action, place);
    return key ? key->dik : 0;
}

EGameActions action_named(const pcstr name)
{
    const game_action* const action = AddedActions::Find(name);
    return action ? action->id : kNOTBINDED;
}

int native_log(lua_State* const L)
{
    lua_getglobal(L, "said");
    lua_pushvalue(L, 1);
    lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1);
    return 0;
}

// A state of Lua with the actions and the quick slots alone.
class Scripts
{
public:
    Scripts()
    {
        start_game();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init([](lua_State*) {}, true);
        lua_State* const L = GEnv.ScriptEngine->lua();
        lua_register(L, "xms_native_log", &native_log);
        ModApi::actions.bind(L);
        ModApi::quick_slots.bind(L);
        run("xms, said, heard = {}, {}, {}");
        run(ModApi::actions.lua);
        run(ModApi::quick_slots.lua);
    }
    ~Scripts() { xr_delete(GEnv.ScriptEngine); }

    void run(const char* const code) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        const int top = lua_gettop(L);
        CHECK(!luaL_dostring(L, code), "%s", lua_tostring(L, -1));
        lua_settop(L, top);
    }
    std::string answer(const char* const expression) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        CHECK(!luaL_dostring(L, (std::string("return tostring(") + expression + ")").c_str()), "%s", lua_tostring(L, -1));
        const std::string text = lua_tostring(L, -1) ? lua_tostring(L, -1) : "";
        lua_pop(L, 1);
        return text;
    }
};
} // namespace

TEST(mod_player, an_action_needs_a_name_and_a_function)
{
    xr_vector<XMS::ModuleAction> actions;
    XMS::ReadActionLine(actions, "lamp", "my_script.on_lamp", "mod_a");
    XMS::ReadActionLine(actions, "lamp", "my_script.on_other", "mod_a");
    XMS::ReadActionKey(actions, "lamp", "gamepad", "gpA", "mod_a");
    XMS::ReadActionKey(actions, "lamp", "release", "true", "mod_a");
    XMS::ReadActionKey(actions, "lamp", "colour", "red", "mod_a");
    XMS::ReadActionKey(actions, "alone", "key", "kF7", "mod_a");
    XMS::ReadActionLine(actions, "Loud Name", "my_script.on_lamp", "mod_a");
    XMS::ReadActionLine(actions, "code", "os.execute('x')", "mod_a");
    CHECK(actions.size() == 4, "%zu", actions.size());
    CHECK(actions[0].function == "my_script.on_lamp" && actions[0].keys[2] == "gpA" && actions[0].release);
    CHECK(!XMS::WhyRefused("mod_a", actions[0]));
    for (size_t i = 1; i < actions.size(); ++i)
        CHECK(XMS::WhyRefused("mod_a", actions[i]), "%s", actions[i].name.c_str());
    CHECK(XMS::WhyRefused(std::string(60, 'm').c_str(), actions[0]));

    CHECK(XMS::NamesFunction("a_script.a_function"));
    for (const pcstr spec : {"", "a", ".a", "a.", "a.b.c", "a b.c", "1a.b", "a.b()"})
        CHECK(!XMS::NamesFunction(spec), "%s", spec);
}

TEST(mod_player, there_are_from_five_to_ten_quick_slots)
{
    XMS::QuickSlotsDecl slots;
    for (const pcstr wrong : {"4", "11", "-5", "many", "5.5", ""})
        XMS::ReadQuickSlotsKey(slots, "count", wrong, "mod_a");
    CHECK(!slots.count);
    XMS::ReadQuickSlotsKey(slots, "count", "10", "mod_a");
    XMS::ReadQuickSlotsKey(slots, "key_10", "kF7", "mod_a");
    XMS::ReadQuickSlotsKey(slots, "gamepad_5", "gpA", "mod_a");
    XMS::ReadQuickSlotsKey(slots, "key_4", "kF8", "mod_a");
    XMS::ReadQuickSlotsKey(slots, "key_11", "kF8", "mod_a");
    CHECK(slots.count == 10 && slots.keys[9] == "kF7" && slots.pads[4] == "gpA" && slots.keys[3].empty());
}

TEST(mod_player, an_action_takes_a_free_key_and_never_one_of_the_game)
{
    start_game();
    const EGameActions lamp = action_named("qa_keys.lamp"), held = action_named("qa_keys.held");
    CHECK(AddedActions::Count() == 4, "%zu", AddedActions::Count());
    CHECK(u32(lamp) >= AddedActions::FirstId && u32(held) >= AddedActions::FirstId);
    CHECK(action_named("qa_keys.wrong") == kNOTBINDED);
    CHECK(key_of(lamp, 0) == SDL_SCANCODE_F6 && !key_of(lamp, 1) && key_of(held, 0) == SDL_SCANCODE_INSERT);
    CHECK(key_of(kFWD, 0) == SDL_SCANCODE_W);
    CHECK(GetBindedAction(SDL_SCANCODE_F6) == lamp);
    CHECK(ActionNameToId("qa_keys.lamp", true) == lamp);

    Console->Execute("bind qa_keys.lamp kF8");
    CHECK(key_of(lamp, 0) == SDL_SCANCODE_F8 && GetBindedAction(SDL_SCANCODE_F8) == lamp);
    Console->Execute("default_controls");
    CHECK(key_of(lamp, 0) == SDL_SCANCODE_F6);
}

TEST(mod_player, the_first_four_quick_slots_are_the_actions_of_the_game)
{
    start_game();
    for (size_t slot = 0; slot < 4; ++slot)
        CHECK(QuickUseAction(slot) == kQUICK_USE_1 + int(slot) && QuickUseSlot(QuickUseAction(slot)) == int(slot));
    for (size_t slot = 4; slot < 6; ++slot)
        CHECK(u32(QuickUseAction(slot)) >= AddedActions::FirstId && QuickUseSlot(QuickUseAction(slot)) == int(slot));
    CHECK(QuickUseAction(6) == kNOTBINDED);
    CHECK(QuickUseSlot(kFWD) == -1 && QuickUseSlot(kNOTBINDED) == -1 && QuickUseSlot(action_named("qa_keys.lamp")) == -1);
    CHECK(key_of(QuickUseAction(4), 0) == SDL_SCANCODE_F7 && !key_of(QuickUseAction(5), 0));
}

TEST(mod_player, the_settings_keep_the_keys_of_a_module_that_is_away)
{
    tests::start_file_system();
    KeptBindings kept;
    CHECK(kept.Keep("bind", "gone.lamp", "kF8") && kept.Keep("bind", "gone.other", nullptr) && kept.Keep("bind_sec", "gone.lamp", "kF9"));
    CHECK(kept.Keep("bind", "quick_use_7", "kF6"));
    CHECK(!kept.Keep("bind", "forward", "kW") && !kept.Keep("bind", "a b.c", "kW"));
    kept.Forget("kF6");
    CMemoryWriter file;
    kept.Save("bind", file);
    const std::string text(reinterpret_cast<const char*>(file.pointer()), file.tell());
    CHECK(text == "bind gone.lamp kF8\r\nbind gone.other\r\n", "%s", text.c_str());
}

TEST(mod_player, the_function_of_an_action_hears_of_the_press)
{
    const Scripts scripts;
    scripts.run("qa_keys = { on_lamp = function(...) heard[#heard + 1] = { ... } end,"
                " on_held = function(pressed) heard[#heard + 1] = { pressed } error('broken') end }");
    const EGameActions lamp = action_named("qa_keys.lamp"), held = action_named("qa_keys.held");
    CHECK(ModuleActions::Press(lamp));
    CHECK(scripts.answer("xms.actions.down('qa_keys.lamp')") == "true");
    ModuleActions::Release(lamp);
    CHECK(scripts.answer("#heard") == "1");
    CHECK(scripts.answer("heard[1][1]") == "true" && scripts.answer("heard[1][2]") == "qa_keys" && scripts.answer("heard[1][3]") == "lamp");

    // One that fails is a line of the log and no more.
    CHECK(ModuleActions::Press(held));
    ModuleActions::Release(held);
    CHECK(scripts.answer("#heard") == "3" && scripts.answer("heard[3][1]") == "false");
    CHECK(!ModuleActions::Press(kFWD) && !ModuleActions::Press(QuickUseAction(4)));
}

TEST(mod_player, a_script_asks_for_an_action_by_its_name)
{
    const Scripts scripts;
    CHECK(scripts.answer("xms.actions_api") == "1" && scripts.answer("#xms.actions.list()") == "4");
    CHECK(scripts.answer("xms.actions.get('qa_keys.lamp').key") == "kF6");
    CHECK(scripts.answer("xms.actions.get('qa_keys.lamp').group") == "Light");
    CHECK(scripts.answer("xms.actions.get('forward').key") == "kW" && scripts.answer("xms.actions.get('forward').module") == "nil");
    CHECK(scripts.answer("xms.actions.get('no_such')") == "nil" && scripts.answer("xms.actions.down(nil)") == "false");
}

TEST(mod_player, without_a_player_the_quick_slots_answer_all_the_same)
{
    const Scripts scripts;
    CHECK(scripts.answer("xms.quick_slots.count()") == "4");
    for (const char* slot : {"0", "5", "-1", "1e300", "0/0"})
        CHECK(scripts.answer((std::string("xms.quick_slots.get(") + slot + ")").c_str()) == "nil", "%s", slot);
    CHECK(scripts.answer("xms.quick_slots.set(1, 'bandage')") == "false" && scripts.answer("#said") == "1");
    CHECK(scripts.answer("xms.quick_slots.use(1)") == "false");
}

TEST(mod_player, a_number_of_a_section_stays_in_its_range)
{
    const std::string text = "[actor]\nright = 3\nhigh = 90\nlow = -2\nword = far\nendless = inf\nempty =\n";
    IReader reader(const_cast<char*>(text.data()), text.size());
    const CInifile ini(&reader);
    const auto read = [&ini](const pcstr key) { return tuned_number(ini, "actor", key, 2.f, 0.5f, 4.f); };
    CHECK(read("right") == 3.f && read("high") == 4.f && read("low") == 0.5f);
    for (const pcstr key : {"word", "endless", "empty", "missing"})
        CHECK(read(key) == 2.f, "%s", key);
}

TEST(mod_player, a_longer_reach_finds_what_lies_further)
{
    const focus::Sight sight{.feet = {0.f, 0.f, 0.f}, .eyes = {0.f, 1.6f, 0.f}, .direction = {0.f, 0.f, 1.f}};
    const Fvector far_off{0.f, 1.6f, 2.5f}, beside{1.5f, 1.6f, 1.f};
    CHECK(!focus::miss(sight, far_off, false, 2.f, 1.f) && focus::miss(sight, far_off, false, 4.f, 1.f));
    CHECK(!focus::miss(sight, beside, false, 4.f, 1.f) && focus::miss(sight, beside, false, 4.f, 2.f));
}
