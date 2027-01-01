// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the scripts of modules have at objects, over the classes of the game and in the life of the world: the tables of an
// object and their failures, the classes of a manifest, the numbers of the systems of the life and what modules wish of it.
#include "xrGame/StdAfx.h"

#include "xrGame/alife/xrServer_Objects_ALife.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/base/object_item_script.h"
#include "xrGame/object/object_item_over.h"
#include "xrGame/object/parts/script_part.h"
#include "xrGame/run/life_measures.h"
#include "xrGame/script/life_wishes.h"
#include "xrGame/script/object_scripts_script.h"
#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_engine.hpp"

#include "life_worlds.h"

#include <limits>
#include <span>
#include <string>
#include <vector>

namespace
{
// ---- the scripts of an object ---------------------------------------------------------------------------------------

int native_log(lua_State* const L)
{
    lua_getglobal(L, "said");
    lua_pushvalue(L, 1);
    lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1);
    return 0;
}

int keep_dispatcher(lua_State* const L)
{
    lua_settop(L, 1);
    lua_setglobal(L, "dispatch");
    return 0;
}

void run(const char* const code)
{
    lua_State* const L = GEnv.ScriptEngine->lua();
    const int top = lua_gettop(L);
    CHECK(!luaL_dostring(L, code), "%s", lua_tostring(L, -1));
    lua_settop(L, top);
}

std::string answer(const std::string& expression)
{
    lua_State* const L = GEnv.ScriptEngine->lua();
    CHECK(!luaL_dostring(L, ("return tostring(" + expression + ")").c_str()), "%s", lua_tostring(L, -1));
    const std::string text = lua_tostring(L, -1) ? lua_tostring(L, -1) : "";
    lua_pop(L, 1);
    return text;
}

// Every class of the engine, the table xms.objects, and what the engine would call in it under the name `dispatch`.
void start_scripts()
{
    static const bool started = [] {
        tests::start_file_system();
        tests::set_settings("[story_ids]\n[spawn_story_ids]\n[a_point]\nclass = QA_POINT\n");
        g_object_factory = xr_new<CObjectFactory>();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(xray::script_export::node::export_all, true);
        lua_State* const L = GEnv.ScriptEngine->lua();
        lua_register(L, "xms_native_log", &native_log);
        ModApi::objects.bind(L);
        lua_register(L, "xms_native_objects_to", &keep_dispatcher);
        run("xms, said, heard = {}, {}, {} function note(...) heard[#heard + 1] = table.concat({ ... }, ' ') end");
        run(ModApi::objects.lua);
        return true;
    }();
    (void)started;
    run("said, heard = {}, {}");
}
} // namespace

TEST(mod_scripts, a_section_names_the_tables)
{
    xr_vector<xr_string> strange;
    const xr_vector<xr_string> tables =
        Parts::script_tables("my_mod.lamp, other.counter,my_mod.lamp, lamp, a.b.c, 1st.lamp, my mod.lamp, .x", strange);
    CHECK(tables == xr_vector<xr_string>({"my_mod.lamp", "other.counter"}));
    CHECK(strange.size() == 5, "%zu", strange.size());

    std::string many = "s.t0";
    for (u32 i = 1; i < 20; ++i)
        many += ", s.t" + std::to_string(i);
    strange.clear();
    CHECK(Parts::script_tables(many.c_str(), strange).size() == 16 && strange.size() == 4);
    strange.clear();
    CHECK(Parts::script_tables("", strange).empty() && strange.empty());
}

TEST(mod_scripts, a_moment_reaches_every_table_in_its_order)
{
    start_scripts();
    run(R"(
        first = {
            lamp = {
                period = 100,
                spawned = function(self) self.count = 0 note("lamp", self.id, self.section, self.object) end,
                think = function(self, dt) self.count = self.count + 1 note("lamp thinks", dt, self.count) end,
                leaving = function(self) note("lamp leaves", self.object) end,
            },
        }
        second = { counter = {
            hit = function(self, hit, bone) hit.power = hit.power / 2 note("counter", bone) end,
            can_be_taken = function(self) return self.free end,
        } }
    )");
    // Thinks, hits and taking; nothing of it where nobody has a method.
    CHECK(answer("dispatch('spawned', 7, 'it', 'a_lamp', 'first.lamp second.counter third.none')") == "7");
    CHECK(answer("dispatch('spawned', 8, 'it', 'a_counter', 'second.counter')") == "6");
    CHECK(answer("dispatch('spawned', 9, 'it', 'nothing', 'third.none')") == "0");
    CHECK(answer("#said") == "1", "%s", answer("table.concat(said, '; ')").c_str());

    run("dispatch('think', 7, 60) dispatch('think', 7, 50) dispatch('think', 7, 99)");
    run("blow = { power = 1 } dispatch('hit', 7, blow, 3)");
    CHECK(answer("blow.power") == "0.5");
    // A refusal is a word of its own; nil is none.
    CHECK(answer("dispatch('can_be_taken', 7)") == "7");
    run("xms.objects.script(7, 'second.counter').free = false");
    CHECK(answer("dispatch('can_be_taken', 7)") == "15");
    // What one object has is no other's.
    CHECK(answer("dispatch('can_be_taken', 8)") == "6");

    run("kept = xms.objects.script(7, 'first.lamp') dispatch('leaving', 7)");
    CHECK(answer("kept.object") == "nil" && answer("xms.objects.script(7, 'first.lamp')") == "nil");
    CHECK(answer("dispatch('think', 7, 1000)") == "0");
    CHECK(answer("table.concat(heard, '; ')") == "lamp 7 a_lamp it; lamp thinks 110 1; counter 3; lamp leaves it", "%s",
        answer("table.concat(heard, '; ')").c_str());
}

TEST(mod_scripts, a_table_that_fails_is_switched_off_alone)
{
    start_scripts();
    run(R"(
        bad = { one = { think = function() error("no") end, hit = function() note("bad hit") end } }
        good = { one = { period = "often", think = function() note("good") end } }
    )");
    CHECK(answer("dispatch('spawned', 1, 'it', 'a', 'bad.one good.one')") == "3");
    CHECK(answer("dispatch('spawned', 2, 'it', 'a', 'bad.one')") == "3");
    run("dispatch('think', 1, 1) dispatch('think', 1, 1)");
    CHECK(answer("dispatch('think', 1, 1)") == "1");
    CHECK(answer("dispatch('hit', 1, {}, 0)") == "1");
    // At the other object it goes on until it has failed there as often.
    CHECK(answer("dispatch('hit', 2, {}, 0)") == "3");
    CHECK(answer("table.concat(heard, '; ')") == "good; good; good; bad hit");
    // The period that is no number, the failure, and that it is switched off.
    CHECK(answer("#said") == "3", "%s", answer("table.concat(said, '; ')").c_str());

    run(R"(
        deep = { one = { hit = function(self, hit) hit.times = hit.times + 1 dispatch('hit', 3, hit, 0) end } }
        blow = { times = 0 }
        dispatch('spawned', 3, 'it', 'a', 'deep.one')
        dispatch('hit', 3, blow, 0)
    )");
    CHECK(answer("blow.times") == "8");
}

// ---- classes --------------------------------------------------------------------------------------------------------

TEST(mod_scripts, a_line_of_classes)
{
    xr_vector<XMS::ModuleClass> classes;
    const auto read = [&](const char* const name, const char* const value) {
        const size_t before = classes.size();
        XMS::ReadClassLine(classes, name, value, "my_mod");
        return classes.size() > before;
    };
    CHECK(read("my_boar", "SM_BOARW, my_mod.se_my_boar"));
    CHECK(classes[0].name == "my_boar" && classes[0].below == "SM_BOARW" && classes[0].script == "my_mod.se_my_boar");
    CHECK(read("_2", "WP_PM ,\tmy_mod.pistol "));
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, const char*>>{
             {"my_boar", "SM_BOARW, my_mod.other"}, {"My_boar", "SM_BOARW, my_mod.x"}, {"2nd", "SM_BOARW, my_mod.x"},
             {"", "SM_BOARW, my_mod.x"}, {"x", "SM_BOARW"}, {"x", "SM_BOARW, se_my_boar"}, {"x", ", my_mod.x"},
             {"x", "SM_BOARWW, my_mod.x"}, {"x", "SM_BOARW, my_mod.a, my_mod.b"}, {"x", ""}})
        CHECK(!read(name, value), "%s = %s", name, value);

    while (classes.size() < XMS::MostClasses)
        CHECK(read(("c" + std::to_string(classes.size())).c_str(), "SM_BOARW, my_mod.x"));
    CHECK(!read("one_more", "SM_BOARW, my_mod.x"));
}

TEST(mod_scripts, a_class_of_a_module_stands_over_one_of_the_game)
{
    start_scripts();
    run(R"(
        class "point" (cse_alife_graph_point)
        function point:__init(section) super(section) end
        class "own_point" (point)
        function own_point:__init(section) super(section) made = (made or 0) + 1 end
        class "broken_point" (point)
        function broken_point:__init(section) super(section) error("broken") end
        class "other_thing" (cse_temporary)
        function other_thing:__init(section) super(section) end
        qa_game = { point = point }
        qa_mod = { own = own_point, broken = broken_point, other = other_thing }
    )");
    luabind::object creator;
    CHECK(GEnv.ScriptEngine->function_object("qa_game.point", creator, LUA_TUSERDATA));
    const CLASS_ID id = TEXT2CLSID("QA_POINT");
    const CObjectItemScript below(creator, id, "qa_point");

    const auto makes = [&](const CObjectItemAbstract& item) {
        CSE_Abstract* object = item.server_object("a_point");
        CHECK(object && object->m_tClassID == id);
        const bool point = smart_cast<CSE_ALifeGraphPoint*>(object) != nullptr;
        F_entity_Destroy(object);
        return point;
    };
    const CObjectItemOver own(below, "my_point", "qa_mod.own", "qa_mod");
    CHECK(own.clsid() == id && !xr_strcmp(own.script_clsid().c_str(), "my_point"));
    CHECK(makes(own) && makes(own) && answer("made") == "2");

    // Whatever is wrong with the class of the module, the object is the game's.
    for (const char* const script : {"qa_mod.broken", "qa_mod.other", "qa_mod.nowhere"})
    {
        const CObjectItemOver bad(below, "bad_point", script, "qa_mod");
        CHECK(makes(bad) && makes(bad), "%s", script);
    }
}

// ---- the numbers of the life ----------------------------------------------------------------------------------------

namespace
{
struct Number
{
    std::string name;
    s64 value, least, most;
};

// Walks the keys as the reader of the file does.
struct Walk
{
    std::vector<Number>& all;
    std::string section;

    void share(const pcstr key, const s64 value, const s64 least, const s64 most)
    {
        all.push_back({section + '.' + key, value, least, most});
    }
    void count(const pcstr key, const s64 value, const s64 least, const s64 most) { share(key, value, least, most); }
    void time(const pcstr key, const s64 value, const s64 least, const s64 most) { share(key, value, least, most); }
    void night(const pcstr key, const life::Night& night)
    {
        share(key, night.from, 0, 23);
        share(key, night.to, 0, 23);
    }
    void shares_of(const pcstr key, const std::span<s32> values, const s64 least, const s64 most)
    {
        for (const s32 value : values)
            share(key, value, least, most);
    }
};

std::vector<Number> numbers_of(life::Measures measures)
{
    std::vector<Number> all;
    LifeRules::each_measures(measures, [&all](const std::string_view section, auto& numbers) {
        Walk walk{all, std::string(section)};
        LifeRules::list_measures(walk, numbers);
    });
    return all;
}

struct Settled
{
    std::shared_ptr<const life::Rules> rules;
    xr_vector<xr_string> faults;
};

Settled settled(std::string text)
{
    xr_vector<xr_string> communities;
    for (const life::Community& one : worlds::ground().rules->communities)
        communities.push_back(one.name);
    IReader reader(text.data(), text.size());
    const CInifile settings(&reader);
    Settled made;
    made.rules = LifeRules::Read(settings, communities, made.faults);
    return made;
}

// The rows that ship with one line of them changed.
Settled with(const std::string& section, const std::string& key, const std::string& value)
{
    std::string text = worlds::shipped_text();
    const size_t head = text.find("\n[" + section + ']');
    const size_t line = head == std::string::npos ? head : text.find('\n' + key + ' ', head);
    CHECK(line != std::string::npos, "[%s] %s is not in the file", section.c_str(), key.c_str());
    text.replace(line + 1, text.find('\n', line + 1) - line - 1, key + " = " + value);
    return settled(std::move(text));
}
} // namespace

TEST(mod_scripts, the_numbers_that_ship_are_those_of_the_code)
{
    const std::string& text = worlds::shipped_text();
    const std::vector<Number> own = numbers_of({}), shipped = numbers_of(settled(text).rules->measures);
    CHECK(own.size() == shipped.size() && own.size() > 140, "%zu", own.size());
    for (size_t i = 0; i < own.size(); ++i)
    {
        CHECK(own[i].value == shipped[i].value, "%s: %d in the file", own[i].name.c_str(), int(shipped[i].value));
        CHECK(own[i].value >= own[i].least && own[i].value <= own[i].most, "%s", own[i].name.c_str());
        const size_t dot = own[i].name.find('.');
        const size_t head = text.find("\n[" + own[i].name.substr(0, dot) + ']');
        CHECK(head != std::string::npos && text.find('\n' + own[i].name.substr(dot + 1) + ' ', head) != std::string::npos,
            "%s is not in the file", own[i].name.c_str());
    }
}

TEST(mod_scripts, a_number_of_the_life_has_its_bounds)
{
    const life::Measures own;
    CHECK(with("life_fights", "most_rounds", "12").rules->measures.fights.most_rounds == 12);
    CHECK(with("life_fights", "night", "20-6").rules->measures.fights.night.from == 20);
    CHECK(with("life_companies", "worth", "1, 2, 3, 4").rules->measures.companies.worth[3] == 4000);

    struct Bad
    {
        const char *section, *key, *value;
    };
    for (const Bad& bad : {Bad{"life_fights", "most_rounds", "5000"}, Bad{"life_fights", "by_surprise", "nan"},
             Bad{"life_fights", "night", "22-25"}, Bad{"life_fights", "help_stays", "1m"},
             Bad{"life_companies", "worth", "1, 2"}, Bad{"life_companies", "calmed", "0.5"}})
    {
        const Settled made = with(bad.section, bad.key, bad.value);
        const std::vector<Number> is = numbers_of(made.rules->measures), was = numbers_of(own);
        for (size_t i = 0; i < was.size(); ++i)
            CHECK(is[i].value == was[i].value, "%s with %s = %s", was[i].name.c_str(), bad.key, bad.value);
        const auto names_it = [&bad](const xr_string& fault) {
            return fault.find(bad.section) != fault.npos && fault.find(bad.key) != fault.npos;
        };
        CHECK(std::ranges::count_if(made.faults, names_it) == 1, "%s = %s", bad.key, bad.value);
    }
}

// ---- what modules wish ----------------------------------------------------------------------------------------------

TEST(mod_scripts, a_wish_has_an_owner_a_matter_and_an_end)
{
    using LifeWishes::Wish;
    constexpr double now = 1000.;
    const life::Rules& rules = *worlds::ground().rules;
    const life::Map& map = *worlds::ground().map;
    const Wish good{.module = "my_mod", .owner = "my_mod.feast", .faction = rules.communities[0].name,
        .outing = rules.outings[0].name, .place = map.places[1].name, .weight = 3., .ends = now + 600.};

    xr_vector<Wish> all;
    const auto refused = [&](const auto& change) {
        Wish wish = good;
        change(wish);
        return LifeWishes::Enter(all, std::move(wish), now) != nullptr;
    };
    CHECK(refused([](Wish& wish) { wish.owner.clear(); }));
    CHECK(refused([](Wish& wish) { wish.outing.clear(), wish.place.clear(); }));
    CHECK(refused([](Wish& wish) { wish.ends = now; }));
    CHECK(refused([](Wish& wish) { wish.ends = std::numeric_limits<double>::infinity(); }));
    CHECK(refused([](Wish& wish) { wish.weight = std::numeric_limits<double>::quiet_NaN(); }));
    CHECK(all.empty());

    // The same wish again takes the place of the first.
    CHECK(!refused([](Wish&) {}) && !refused([](Wish& wish) { wish.weight = 1000., wish.ends = 1e12; }) && all.size() == 1);
    CHECK(all[0].weight == LifeWishes::heaviest && all[0].ends == now + LifeWishes::longest);

    const xr_vector<life::Wish> told = LifeWishes::Numbers(all, rules, map, now, 5000);
    CHECK(told.size() == 1 && told[0].community == 0 && told[0].outing == 0 && told[0].place == 1);
    CHECK(told[0].weight == life::Wish::most && told[0].until == 5000 + 30 * life::day);
    all[0].place = "a_place_of_no_game";
    CHECK(LifeWishes::Numbers(all, rules, map, now, 5000).empty());

    for (u32 company = 1; company < LifeWishes::of_one; ++company)
        CHECK(!refused([&](Wish& wish) { wish.faction.clear(), wish.company = company; }), "%u", company);
    CHECK(refused([](Wish& wish) { wish.company = 1000; }));
    CHECK(!refused([](Wish& wish) { wish.owner = "my_mod.other"; }));
    CHECK(LifeWishes::Withdraw(all, "my_mod.feast") && all.size() == 1 && !LifeWishes::Withdraw(all, "my_mod.feast"));
    // One that is over makes room.
    CHECK(!LifeWishes::Enter(all, {.owner = "my_mod.x", .outing = rules.outings[0].name, .ends = now + 7200.}, now + 3600.));
    CHECK(all.size() == 1);
}

TEST(mod_scripts, a_wish_weighs_in_a_choice)
{
    using worlds::begins;
    using life::day;
    life::Alone alone;
    // How many are about each kind of errand, over two days.
    const auto seen = [&](const std::span<const life::Wish> wishes) {
        worlds::Game game(worlds::ground(), worlds::Course{.seed = 5}, alone);
        std::vector<u32> by_outing(game.rules().outings.size());
        game.world.prefer(wishes);
        game.live(2 * day, [&](const worlds::Game& now) {
            for (const life::Company& one : now.state->companies)
                if (one.count && one.outing != life::none8)
                    ++by_outing[one.outing];
        });
        return std::pair(std::move(by_outing), life::hash(*game.state));
    };
    const auto [plain, as_ever] = seen({});
    // An errand that is chosen by its weight: what is given by order or by rota no wish moves.
    const worlds::Game named(worlds::ground(), worlds::Course{.seed = 5}, alone);
    const auto& outings = named.rules().outings;
    u8 favourite = life::none8;
    for (u8 i = 0; i < plain.size(); ++i)
    {
        if (outings[i].weight && (favourite == life::none8 || plain[i] > plain[favourite]))
            favourite = i;
    }
    CHECK(favourite != life::none8);

    // What is over, and what is meant for nobody, changes nothing.
    const life::Wish idle[]{{.outing = favourite, .weight = life::Wish::least, .until = begins},
        {.company = 0x0fffffff, .outing = favourite, .weight = life::Wish::least, .until = begins + 9 * day}};
    CHECK(seen(idle).second == as_ever);

    const life::Wish against[]{{.outing = favourite, .weight = life::Wish::least, .until = begins + 9 * day}};
    const life::Wish twice[]{against[0], {.outing = favourite, .weight = 900, .until = begins + 9 * day}};
    const auto [fewer, changed] = seen(against);
    CHECK(fewer[favourite] < plain[favourite], "%u, and %u without the wish", fewer[favourite], plain[favourite]);
    // The strongest of them counts, in any order.
    CHECK(seen(twice).second == changed);
}
