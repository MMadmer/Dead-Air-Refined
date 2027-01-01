// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What modules add to the interface: the rows of their mod.ltx, the menu of a thing in Lua, the boosters with names.
#include "Include/xrAPI/xrAPI.h"
#include "xrCore/xrCore.h"
#include "xrScriptEngine/script_engine.hpp"

#include "check.h"
#include "interface/mod_item_menu.h"
#include "player/named_boosters.h"
#include "xrXms/xms_interface.h"

#include <limits>
#include <string>

namespace
{
XMS::InterfaceRows rows_of(const std::initializer_list<XMS::IniRecord> records, const pcstr module = "mod_a")
{
    XMS::InterfaceRows rows;
    XMS::ReadInterfaceRows(module, {records.begin(), records.size()}, rows);
    return rows;
}

int native_log(lua_State* const L)
{
    lua_getglobal(L, "said");
    lua_pushvalue(L, 1);
    lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1);
    return 0;
}

// A state of Lua with the menu of things alone.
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
        ModApi::item_menu.bind(L);
        run("xms, said, chosen = {}, {}, {}");
        run(ModApi::item_menu.lua);
    }
    ~Scripts() { xr_delete(GEnv.ScriptEngine); }

    void run(const char* const code) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        const int top = lua_gettop(L);
        CHECK(!luaL_dostring(L, code), "%s", lua_tostring(L, -1));
        lua_settop(L, top);
    }
    int count(const char* const of) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        CHECK(!luaL_dostring(L, (std::string("return #") + of).c_str()));
        const int count = int(lua_tointeger(L, -1));
        lua_pop(L, 1);
        return count;
    }
};

std::string captions(const pcstr section, const pcstr kind)
{
    std::string all;
    for (const mod_item_menu::Row& row : mod_item_menu::rows(section, kind, nullptr))
        all += (all.empty() ? "" : " ") + std::string(row.caption.c_str());
    return all;
}
} // namespace

TEST(mod_interface, a_filter_takes_what_passes_both_lists)
{
    CHECK(XMS::ThingFilter{}.Takes("medkit", "medicine"));
    const XMS::ThingFilter sections{.sections = "wpn_ak*, medkit"};
    CHECK(sections.Takes("wpn_ak74", "weapons") && sections.Takes("medkit", "medicine") && !sections.Takes("medkit_army", "medicine"));
    const XMS::ThingFilter both{.sections = "med*", .kinds = "medicine, food"};
    CHECK(both.Takes("medkit", "medicine") && !both.Takes("medkit", "misc") && !both.Takes("bread", "food"));
    CHECK(both.StrangeKind().empty());
    CHECK(XMS::ThingFilter{.kinds = "food, guns"}.StrangeKind() == "guns");
}

TEST(mod_interface, a_row_of_the_menu_needs_a_function)
{
    const XMS::InterfaceRows rows = rows_of({{"item_menu.open", "caption", "\"Open\""}, {"item_menu", "open", "my_menu.open"},
        {"item_menu", "bad", "os.execute('x')"}, {"item_menu", "Bad Name", "my_menu.open"}, {"item_menu", "open", "my_menu.other"},
        {"item_menu.open", "kinds", "misc"}, {"item_menu.open", "when", "no function"}, {"item_menu.none", "caption", "x"}});
    CHECK(rows.item_menu.size() == 1);
    const XMS::ItemMenuRow& row = rows.item_menu.front();
    CHECK(row.module == "mod_a" && row.name == "open" && row.action == "my_menu.open");
    CHECK(row.caption == "Open" && row.when.empty() && row.what.kinds == "misc");
}

TEST(mod_interface, the_time_of_a_booster_is_held_in_its_range)
{
    const XMS::InterfaceRows rows = rows_of({{"boosters", "calm", "90"}, {"boosters", "short", "0"}, {"boosters", "long", "1e9"},
        {"boosters", "none", "nan"}, {"booster.calm", "icon", "heart"}, {"booster.calm", "boost_max_weight", "10"},
        {"booster.calm", "boost_burn_immunity", "x"}});
    CHECK(rows.boosters.size() == 4);
    CHECK(rows.boosters[0].seconds == 90.f && rows.boosters[0].icon == "heart" && rows.boosters[0].gives.size() == 1);
    const Fvector2& limits = XMS::g_usual_booster->lasts_limits;
    CHECK(rows.boosters[1].seconds == limits.x && rows.boosters[2].seconds == limits.y);
    CHECK(rows.boosters[3].seconds == XMS::g_usual_booster->lasts && rows.boosters[3].icon == "flask");
}

TEST(mod_interface, a_name_and_a_slot_belong_to_the_first_module)
{
    XMS::InterfaceRows rows = rows_of({{"boosters", "calm", "90"}, {"inventory_places", "glasses", "28"}});
    const XMS::IniRecord later[]{{"boosters", "calm", "10"}, {"inventory_places", "mask", "28"}, {"inventory_places", "glasses", "27"},
        {"inventory_places", "map", "27"}};
    XMS::ReadInterfaceRows("mod_b", later, rows);
    CHECK(rows.boosters.size() == 1 && rows.boosters.front().seconds == 90.f);
    CHECK(rows.places.size() == 2 && rows.places[0].name == "glasses" && rows.places[1].name == "map" && rows.places[1].slot == 27);
}

TEST(mod_interface, a_place_is_over_a_slot_the_window_does_not_show)
{
    const XMS::InterfaceRows rows = rows_of({{"inventory_places", "knife", "1"}, {"inventory_places", "outfit", "7"},
        {"inventory_places", "far", "29"}, {"inventory_places", "half", "16.5"}, {"inventory_places", "less", "-1"},
        {"inventory_places", "pda", "8"}, {"inventory_places", "belt", "16"}, {"inventory_place.pda", "kinds", "misc"},
        {"inventory_place.belt", "kinds", "misc"}});
    CHECK(rows.places.size() == 2 && rows.places[0].slot == 8 && rows.places[1].slot == 16);
    // What lies in a slot of the game has to be made for it: the module may go.
    CHECK(rows.places[0].what.empty() && rows.places[1].what.kinds == "misc");
}

TEST(mod_interface, the_menu_shows_the_rows_a_thing_passes)
{
    const Scripts scripts;
    CHECK(captions("medkit", "medicine").empty());
    scripts.run(R"(
        xms.item_menu.add{ caption = "all", action = function() end }
        xms.item_menu.add{ caption = "food", kinds = { "food" }, action = function() end }
        xms.item_menu.add{ sections = "med*", when = function() return "named" end, action = function() end }
        xms.item_menu.add{ caption = "never", when = function() return false end, action = function() end }
        gone = xms.item_menu.add{ caption = "gone", action = function() end }
    )");
    CHECK(captions("medkit", "medicine") == "all named gone");
    scripts.run("gone.remove()");
    CHECK(captions("bread", "food") == "all food");
    CHECK(scripts.count("said") == 0);
}

TEST(mod_interface, a_row_that_fails_takes_nothing_else_along)
{
    const Scripts scripts;
    scripts.run(R"(
        xms.item_menu.add{ caption = "broken", when = function() error("no") end, action = function() end }
        xms.item_menu.add{ caption = "nowhere", action = "no_such_script.fn" }
        xms.item_menu.add{ caption = "good", action = function(thing, count) chosen[#chosen + 1] = count end }
        xms.item_menu.add{ caption = "no action" }
        xms.item_menu.add{ action = function() end }
        xms.item_menu.add("text")
    )");
    CHECK(scripts.count("said") == 3);
    CHECK(captions("medkit", "medicine") == "nowhere good" && captions("medkit", "medicine") == "nowhere good");
    CHECK(scripts.count("said") == 4, "a failure is said once");
    for (const mod_item_menu::Row& row : mod_item_menu::rows("medkit", "medicine", nullptr))
        mod_item_menu::choose(row.id, nullptr, 3);
    mod_item_menu::choose(1000, nullptr, 1);
    CHECK(scripts.count("chosen") == 1 && scripts.count("said") == 5);
}

TEST(mod_interface, a_booster_gives_what_a_medicine_may)
{
    XMS::BoosterRow row;
    row.name = "calm";
    row.gives = {{"boost_burn_immunity", 5.f}, {"boost_max_weight", 20.f}, {"boost_luck", 1.f}, {"boost_health_restore", -1.f}};
    const vitals::NamedMedicine made = named_boosters::medicine(row, std::numeric_limits<float>::infinity());
    CHECK(made.left == XMS::g_usual_booster->lasts && made.whole == made.left && made.gives.size() == 3);
    CHECK(made.gives[0] == std::pair(eBoostBurnImmunity, 1.f) && made.gives[1] == std::pair(eBoostMaxWeight, 20.f));
    CHECK(made.gives[2].second == 0.f);
}

TEST(mod_interface, a_booster_wears_off_and_takes_back_what_it_gave)
{
    const vitals::Around around{.now = 5.f, .time_factor = 10.f};
    vitals::Needs needs;
    needs.named.push_back({"calm", 2.f, 2.f, {{eBoostBurnImmunity, 0.5f}, {eBoostMaxWeight, 20.f}}});
    needs.named.push_back({"long", 9.f, 9.f, {{eBoostBurnImmunity, 0.25f}}});
    // Game seconds: a real one and a half.
    vitals::wear_off(needs, around, 15.f);
    CHECK(needs.named.size() == 2 && needs.ended.empty());
    CHECK(vitals::boosted(needs, eBoostBurnImmunity) == 0.75f && vitals::boosted(needs, eBoostMaxWeight, 30.f) == 50.f);
    vitals::wear_off(needs, around, 15.f);
    CHECK(needs.named.size() == 1 && needs.ended.size() == 1 && !xr_strcmp(needs.ended.front(), "calm"));
    CHECK(vitals::boosted(needs, eBoostBurnImmunity) == 0.25f && vitals::boosted(needs, eBoostMaxWeight, 30.f) == 30.f);
}
