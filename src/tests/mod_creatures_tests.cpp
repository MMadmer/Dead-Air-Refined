// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What mods may say to people and mutants: a hit as its handlers see it and leave it, the flags over a mutant's skills, how
// people feel a blow, and xms.creatures without a game.
#include "xrGame/StdAfx.h"

#include "xrGame/base/Hit.h"
#include "xrGame/base/ModEvents.h"
#include "xrGame/base/game_event.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/creature/ai/monsters/brain_flags.h"
#include "xrGame/creature/ai/monsters/skills.h"
#include "xrGame/creature/ai/monsters/state_defs.h"
#include "xrGame/creature/blow_feel.h"
#include "xrGame/object/script_game_object.h"
#include "xrGame/object/script_hit.h"
#include "xrGame/script/mod_creatures_script.h"
#include "xrGame/script/mod_events_script.h"
#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_engine.hpp"

#include "check.h"

#include <fstream>
#include <iterator>
#include <limits>
#include <string>

namespace
{
constexpr float no_number = std::numeric_limits<float>::quiet_NaN();

const ModEvents::Event s_hit{"npc_on_before_hit"};

SHit a_hit()
{
    Fvector forward{0.f, 0.f, 1.f};
    return SHit(.4f, forward, nullptr, 7, Fvector{0.f, 0.f, 0.f}, 30.f, ALife::eHitTypeFireWound, 0.f, false);
}

BlowRules blow_rules(const std::string& text)
{
    std::string kept = text;
    IReader reader(kept.data(), kept.size());
    const CInifile ini(&reader);
    return BlowRules(ini, "ai_blow");
}

int native_log(lua_State* const L)
{
    lua_getglobal(L, "said");
    lua_pushvalue(L, 1);
    lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1);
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
    const int top = lua_gettop(L);
    CHECK(!luaL_dostring(L, ("return tostring(" + expression + ")").c_str()), "%s", lua_tostring(L, -1));
    const std::string said = lua_tostring(L, -1) ? lua_tostring(L, -1) : "";
    lua_settop(L, top);
    return said;
}

// The scripts' side of the engine over an empty game, with the two parts of xms and the table of names axr_main would have.
void start_scripts()
{
    static const bool started = [] {
        tests::start_file_system();
        tests::set_settings("[story_ids]\n[spawn_story_ids]\n");
        g_object_factory = xr_new<CObjectFactory>();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(xray::script_export::node::export_all, true);
        lua_State* const L = GEnv.ScriptEngine->lua();
        lua_register(L, "xms_native_log", &native_log);
        ModApi::events.bind(L);
        ModApi::creatures.bind(L);
        run(R"(
            xms, said, intercepts = {}, {}, { npc_on_before_hit = {} }
            function xms_native_callback_names() return intercepts end
        )");
        run(ModApi::events.lua);
        run(ModApi::creatures.lua);
        return true;
    }();
    (void)started;
}
} // namespace

TEST(mod_creatures, a_hit_takes_what_a_handler_has_changed)
{
    SHit hit = a_hit();
    CScriptHit shown(hit, nullptr);
    CHECK(!shown.change(hit));
    CHECK(hit.power == .4f && hit.impulse == 30.f && hit.dir.z == 1.f && hit.hit_type == ALife::eHitTypeFireWound);

    shown.m_fPower = .1f;
    shown.m_fImpulse = -5.f;
    shown.m_tDirection.set(0.f, 4.f, 0.f);
    shown.m_tHitType = ALife::eHitTypeBurn;
    shown.set_tag("acid");
    CHECK(!shown.change(hit));
    CHECK(hit.power == .1f && hit.impulse == 0.f && hit.hit_type == ALife::eHitTypeBurn);
    CHECK_NEAR(hit.dir.y, 1.f, 1e-6f);
    CHECK(hit.tag == shared_str("acid"));

    shown.m_fPower = 1e9f;
    CHECK(!shown.change(hit) && hit.power == CScriptHit::most_power);
}

TEST(mod_creatures, a_hit_keeps_its_own_where_a_handler_leaves_no_number)
{
    SHit hit = a_hit();
    CScriptHit shown(hit, nullptr);
    shown.m_fPower = no_number;
    shown.m_fImpulse = std::numeric_limits<float>::infinity();
    shown.m_tDirection.set(0.f, 0.f, 0.f);
    const pcstr wrong = shown.change(hit);
    CHECK(wrong && !xr_strcmp(wrong, "power"));
    CHECK(hit.power == .4f && hit.impulse == 30.f && hit.dir.z == 1.f);

    // What the game itself has made greater than a handler may is nobody's mistake.
    hit = a_hit();
    hit.power = 2.f * CScriptHit::most_power;
    CHECK(!CScriptHit(hit, nullptr).change(hit) && hit.power == 2.f * CScriptHit::most_power);
}

TEST(mod_creatures, the_tag_goes_with_the_hit)
{
    SHit hit = a_hit();
    hit.tag = "my_mod.acid";
    const GameEvent event = GameEvent::Hit(12, hit);
    CHECK(event.as<SHit>().tag == hit.tag);
    CHECK(!xr_strcmp(CScriptHit(event.as<SHit>(), nullptr).tag(), "my_mod.acid"));
    CHECK(!xr_strcmp(CScriptHit(a_hit(), nullptr).tag(), ""));
}

TEST(mod_creatures, flags_have_names_and_an_end)
{
    BrainFlags flags;
    CHECK(flags.set("scared", true) && flags.raised("scared") && !flags.raised("Scared"));
    CHECK(flags.set("scared", true) && flags.set("scared", false) && !flags.raised("scared"));
    CHECK(flags.set("never_raised", false));
    for (const pcstr name : {"", "two words", "a,b", "a:b", "!a"})
        CHECK(!flags.set(name, true), "%s", name);
    CHECK(!flags.set(nullptr, true) && !flags.set(std::string(BrainFlags::longest_name + 1, 'a').c_str(), true));

    for (size_t i = 0; i < BrainFlags::most; ++i)
        CHECK(flags.set(std::to_string(i).c_str(), true));
    CHECK(!flags.set("one_more", true) && flags.set("7", true));
    CHECK(flags.set("7", false) && flags.set("one_more", true));
}

TEST(mod_creatures, a_skill_asks_for_a_flag)
{
    struct Mind final : Skills::Chooser
    {
        BrainFlags flags;
        bool holds(const Skills::Condition& condition) override
        {
            return condition.word == Skills::Word::flag && flags.raised(condition.name);
        }
        bool can_begin(u32) override { return true; }
        bool done() override { return false; }
    };

    constexpr Skills::Row rows[] = {{"flee", "10, Panic, flag:my_mod.scared, !flag:tamed"}, {"rest", "0, Rest"}};
    Skills::Table table;
    for (const Skills::Row& row : rows)
    {
        Skills::Skill skill;
        xr_string mistake;
        CHECK(Skills::read(row, skill, mistake), "%s", mistake.c_str());
        table.put(std::move(skill));
    }
    Skills::Skill skill;
    xr_string mistake;
    CHECK(!Skills::read({"row", "1, Panic, flag"}, skill, mistake) && mistake.find("takes a name") != mistake.npos);

    Mind mind;
    Skills::Choice choice(table);
    const auto state = [&] { return choice.choose(mind, u32(-1), 1000)->state; };
    CHECK(state() == eStateRest);
    mind.flags.set("my_mod.scared", true);
    CHECK(state() == eStatePanic);
    mind.flags.set("tamed", true);
    CHECK(state() == eStateRest);
}

TEST(mod_creatures, a_blow_is_felt_as_it_always_was)
{
    std::ifstream file(
        GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/dead_air_x64_ai.ltx",
        std::ios::binary);
    const std::string shipped(std::istreambuf_iterator<char>(file), {});
    CHECK(!shipped.empty());

    using Part = BlowRules::Part;
    for (const std::string& text : {shipped, std::string("[other]\n")})
    {
        const BlowRules rules = blow_rules(text);
        const auto felt = [&](const Part part, const float impulse, const float wound, const float aim, const float step) {
            const BlowRules::Felt is = rules.felt(part, impulse, wound);
            CHECK_NEAR(is.aim, aim, 1e-6f, "part %d", int(part));
            CHECK_NEAR(is.step, step, 1e-6f, "part %d", int(part));
        };
        felt(Part::body, 50.f, 0.f, .4f, .175f);
        felt(Part::head, 1.f, .6f, 1.f, .35f);
        felt(Part::arm, 500.f, 0.f, 1.f, .35f);
        felt(Part::leg, 100.f, .1f, .6f, .7f);
    }
}

TEST(mod_creatures, a_wrong_number_of_a_blow_is_not_taken)
{
    const BlowRules rules = blow_rules(
        "[ai_blow]\nhard_push = 0\nhard_wound = soft\naim_body = 7\nstep_body = nan\naim_leg = 0.25\n");
    const BlowRules::Felt body = rules.felt(BlowRules::Part::body, 1.f, 0.f);
    const BlowRules::Felt leg = rules.felt(BlowRules::Part::leg, 0.f, .6f);
    CHECK_NEAR(body.aim, 1.f, 1e-6f);
    CHECK_NEAR(body.step, .35f, 1e-6f);
    CHECK_NEAR(leg.aim, .25f, 1e-6f);
    CHECK_NEAR(leg.step, .7f, 1e-6f);
}

TEST(mod_creatures, a_handler_changes_the_hit_it_is_shown)
{
    start_scripts();
    run(R"(
        handle = xms.events.on("npc_on_before_hit", function(npc, hit_, bone)
            kept, seen = hit_, hit_.tag .. " " .. bone
            hit_.power, hit_.type, hit_.tag = hit_.power / 2, hit.shock, "answered"
            return hit_.impulse < 100
        end)
    )");
    SHit hit = a_hit();
    hit.tag = "given";
    const auto ask = [&] {
        CScriptHit own(hit, nullptr);
        const luabind::object shown(GEnv.ScriptEngine->lua(), own);
        const bool allowed = s_hit.ask(static_cast<CScriptGameObject*>(nullptr), shown, hit.boneID);
        CScriptHit* const none = nullptr;
        const CScriptHit* const changed = luabind::object_cast_nothrow<CScriptHit*>(shown, none);
        CHECK(changed);
        return allowed && changed && !changed->change(hit);
    };
    CHECK(ask());
    CHECK(answer("seen") == "given 7");
    CHECK_NEAR(hit.power, .2f, 1e-6f);
    CHECK(hit.hit_type == ALife::eHitTypeShock && hit.tag == shared_str("answered"));
    // The object is Lua's own.
    CHECK(answer("kept.tag") == "answered");

    hit.impulse = 200.f;
    CHECK(!ask());
    CHECK_NEAR(hit.power, .2f, 1e-6f);
    run("handle.remove()");
}

TEST(mod_creatures, a_global_of_an_old_mod_tells_the_classic_ones_itself)
{
    start_scripts();
    run(R"(
        heard = 0
        intercepts.npc_on_before_hit[function() heard = heard + 1 end] = true
        handle = xms.events.on("npc_on_before_hit", function() heard = heard + 10 end)
    )");
    s_hit.tell(1);
    CHECK(answer("heard") == "11");
    run("function CAI_Stalker__BeforeHitCallback() return true end");
    s_hit.tell(1);
    CHECK(answer("heard") == "21");
    run("CAI_Stalker__BeforeHitCallback = nil handle.remove()");
}

TEST(mod_creatures, scripts_ask_for_a_mutant_by_name_and_object)
{
    start_scripts();
    CHECK(answer("xms.creatures_api") == "1");
    run("said = {}");
    CHECK(answer("xms.creatures.set_flag(nil, 'scared', true)") == "false");
    CHECK(answer("xms.creatures.set_flag(hit(), nil, true)") == "false");
    CHECK(answer("xms.creatures.flag(nil, 'scared')") == "false");
    CHECK(answer("xms.creatures.skill(nil)") == "nil");
    CHECK(answer("#said") == "4");
}
