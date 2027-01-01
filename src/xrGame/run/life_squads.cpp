// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The squads of the game and the companies of the life (docs/dead-air/LIFE.md, 8, 2 and 4).
// What a company is about gets into the fields of its squad and to its place in the world; what a script does to a
// squad gets to the life. The steps of the base scripts are done by the Lua half, dead_air_x64_life.script.

#include "pch_script.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_online_offline_group_brain.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_simulator.h"
#include "alife/life_evidence.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/offline_leg.h"
#include "alife/xms_game.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/character_definitions.h"
#include "base/factions.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/visual_memory_manager.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"
#include "xrAICore/Navigation/game_graph.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace LifeSquads
{
namespace
{
using LifeCarry::Carried;
using LifeCarry::Order;
using LifeDecisions::Decision;
using LifeDecisions::HeldByScript;

constexpr u16 no_object = 0xffff;

// configs\engine\life_squads.ltx
struct Habits
{
    float noticed_within;
    int lair_mark, half_as_gladly;
    u32 looked_at, thoughts;

    void Read(const Tuning::Section& in)
    {
        in(noticed_within, "noticed_within");
        in(lair_mark, "lair_mark", 0, 10'000);
        in(half_as_gladly, "half_as_gladly", 1, 100'000);
        in(looked_at, "looked_at");
        in(thoughts, "thoughts");
    }
};
const Tuning::Table<Habits> g_squads{"engine_life_squads"};

// What the functions of the Lua half answer; a failed one counts as Refused, and the life chooses again.
enum class Answer
{
    Done,
    Refused,
    Gone
};

template <typename... Arguments>
Answer ask_script(const pcstr function, const Arguments&... arguments)
{
    return Answer(int(LifeLua::Number(function, double(Answer::Refused), arguments...)));
}

// ---- who and where --------------------------------------------------------------------------------------------------

CSE_ALifeDynamicObject* object_of(const u16 id)
{
    const CALifeSimulator* const alife = ai().get_alife();
    return alife && id != no_object ? alife->objects().object(id, true) : nullptr;
}

CSE_ALifeOnlineOfflineGroup* squad_of(CSE_ALifeDynamicObject* const object)
{
    return object ? smart_cast<CSE_ALifeOnlineOfflineGroup*>(object) : nullptr;
}

CSE_ALifeMonsterAbstract* member_of(CSE_ALifeDynamicObject* const object)
{
    return object ? smart_cast<CSE_ALifeMonsterAbstract*>(object) : nullptr;
}

u16 terrain_of(const LifeView::World& world, const life::Index place)
{
    return place < world.map->places.size() ? world.map->places[place].object : no_object;
}

bool is_seen(const CSE_ALifeMonsterAbstract& member)
{
    const CActor* const actor = Actor();
    if (!member.m_bOnline || !actor || !g_pGameLevel)
        return false;
    IGameObject* const found = Level().Objects.net_Find(member.ID);
    const CGameObject* const object = found ? smart_cast<CGameObject*>(found) : nullptr;
    return object && (object->Position().distance_to(actor->Position()) < g_squads->noticed_within ||
                         actor->memory().visual().visible_right_now(object));
}

bool is_seen(const CSE_ALifeOnlineOfflineGroup& squad)
{
    if (!squad.m_bOnline)
        return false;
    for (const auto& [id, member] : squad.squad_members())
        if (CSE_Abstract::is_live_object(member) && is_seen(*member))
            return true;
    return false;
}

// Whoever a module has brought is that module's: nobody releases him or takes him in.
bool is_owned(const CSE_ALifeOnlineOfflineGroup& squad)
{
    if (XmsSaves::ObjectOwner(squad.ID))
        return true;
    for (const auto& [id, member] : squad.squad_members())
        if (XmsSaves::ObjectOwner(id))
            return true;
    return false;
}

// ---- who leads a squad ----------------------------------------------------------------------------------------------

bool goals_are_foreign()
{
    return HeldByScript(Decision::SquadGoal) || HeldByScript(Decision::MayGo) || HeldByScript(Decision::HowGood);
}

void tell_who_leads(const u16 squad, const bool by_script, const life::Index goal)
{
    LifeFacts::Tell(life::fact::Held{squad, by_script, goal, goals_are_foreign()});
}

// The terrain a script sends it to; none when it is no terrain.
life::Index goal_of_script(const u16 squad)
{
    return LifeView::Place(u16(LifeLua::Number("dead_air_x64_life.goal_of_script", no_object, squad)));
}

// One a script leads walks by the old mechanism, step by step in the schedule.
void set_leader(CSE_ALifeOnlineOfflineGroup& squad, const bool by_script)
{
    if (squad.brain().led_by_script() == by_script)
        return;
    CALifeScheduleRegistry& scheduled = squad.alife().scheduled();
    if (!by_script)
        scheduled.remove(&squad, true);
    squad.brain().led_by_script(by_script);
    if (by_script && !squad.m_bOnline)
        scheduled.add(&squad);
}

// ---- the community of a person --------------------------------------------------------------------------------------

bool set_community(CSE_ALifeMonsterAbstract& person, const pcstr name)
{
    auto* const trader = smart_cast<CSE_ALifeTraderAbstract*>(&person);
    CHARACTER_COMMUNITY joined;
    joined.set(name, true);
    if (!trader || joined.index() == NO_COMMUNITY_INDEX)
        return false;
    trader->SetCommunity(joined.index());
    person.s_team = joined.team();
    return true;
}

// A squad for one who joins a community is made of a section its own squads have, by community and step of rank: noted
// from those that are looked at, eight a frame.
xr_map<std::pair<shared_str, u8>, shared_str> s_sections;

void note_section(const LifeView::World& world, const life::Company& company, const CSE_ALifeOnlineOfflineGroup& squad)
{
    constexpr u16 of_a_story = life::Flags::Held | life::Flags::Asked | life::Flags::Player;
    if (company.community < world.rules->communities.size() && !(company.flags & of_a_story) && !is_owned(squad))
        s_sections[{world.rules->communities[company.community].name.c_str(), company.step}] = squad.s_name;
}

// The one nearest in rank; empty when no squad of the community was looked at yet.
shared_str section_of(const shared_str& community, const u8 step)
{
    shared_str nearest;
    int least = 0;
    for (auto it = s_sections.lower_bound({community, u8(0)});
        it != s_sections.end() && it->first.first == community; ++it)
    {
        const int distance = std::abs(int(it->first.second) - int(step));
        // a game with other modules may have ended since it was noted
        if ((nearest.size() && distance >= least) || !pSettings->section_exist(it->second))
            continue;
        nearest = it->second;
        least = distance;
    }
    return nearest;
}

// ---- people who go over ---------------------------------------------------------------------------------------------

// Whether a person may leave his squad for another now. Both are objects or neither is: who goes over is not to appear
// or to vanish by it.
Carried may_go_over(const CSE_ALifeMonsterAbstract* const person, const u16 to)
{
    if (!person || person->m_group_id == no_object || XmsSaves::ObjectOwner(person->ID))
        return Carried::Void;
    const auto* const from = squad_of(object_of(person->m_group_id));
    if (!from || from->ID == to || is_owned(*from))
        return Carried::Void;
    if (to != no_object)
    {
        const auto* const squad = squad_of(object_of(to));
        if (!squad || is_owned(*squad))
            return Carried::Void;
        if (squad->m_bOnline != person->m_bOnline)
            return Carried::Later;
    }
    return is_seen(*person) ? Carried::Later : Carried::Done;
}

Carried go_over(const u16 person, const u16 to, const pcstr section)
{
    return ask_script("dead_air_x64_life.move", person, to, section) == Answer::Done ? Carried::Done : Carried::Void;
}
} // namespace

// ---- what the Lua half says -----------------------------------------------------------------------------------------

void tell_arrived(const u16 squad, const u16 terrain)
{
    if (const life::Index place = LifeView::Place(terrain); place != life::none)
        LifeFacts::Tell(life::fact::Arrived{squad, place});
}

void tell_held(const u16 squad, const bool by_script, const u16 terrain)
{
    auto* const group = squad_of(object_of(squad));
    if (!group)
        return;
    set_leader(*group, by_script);
    tell_who_leads(squad, by_script, by_script ? LifeView::Place(terrain) : life::none);
}

void tell_chose(const u16 squad, const u16 terrain)
{
    if (const life::Index place = LifeView::Place(terrain); place != life::none)
        LifeFacts::Tell(life::fact::Chose{squad, place});
}

// Its goal is due: the life chooses, or asks once more.
void tell_again(const u16 squad)
{
    if (const life::Company* const company = LifeView::Squad(squad))
        LifeFacts::Tell(life::fact::Void{~0u, life::nobody, company->key});
}

void tell_community(const u16 squad, const pcstr name)
{
    const LifeView::World& world = LifeView::Now();
    const auto* const group = squad_of(object_of(squad));
    if (!world || !group || !name)
        return;
    const u8 joined = world.rules->community_named(name);
    if (joined == life::none8)
        return;
    for (const auto& [id, member] : group->squad_members())
        LifeFacts::Tell(life::fact::Community{id, joined});
}

// The community its people have gone over to, as the first of them alive has it; empty while he is of the one he was made
// for.
pcstr faction_of(const u16 squad)
{
    const auto* const group = squad_of(object_of(squad));
    if (!group)
        return "";
    for (const auto& [id, member] : group->squad_members())
    {
        if (!CSE_Abstract::is_live_object(member) || !member->g_Alive())
            continue;
        auto* const person = smart_cast<CSE_ALifeTraderAbstract*>(member);
        if (!person)
            continue;
        const bool is_his_own = person->Community() == character_of(person->specific_character()).community;
        return is_his_own ? "" : person->CommunityName();
    }
    return "";
}

// The terrain it stays at or goes to; 65535 when there is none, -1 when the life does not know the squad.
int target_of(const u16 squad)
{
    const life::Company* const company = LifeView::Squad(squad);
    if (!company)
        return -1;
    return terrain_of(LifeView::Now(), company->place != life::none ? company->place : company->goal);
}

bool is_staying(const u16 squad)
{
    const life::Company* const company = LifeView::Squad(squad);
    return company && company->place != life::none;
}

// A script leads it. What was ordered through xms.life is led by the life.
bool is_held(const u16 squad) { return IsLedByScript(squad); }

bool is_led_by_life(const u16 squad)
{
    const auto* const group = squad_of(object_of(squad));
    return group && !group->brain().led_by_script();
}

// The terrain a garrison is written for, -1 for every other squad.
int garrison_of(const u16 squad)
{
    const LifeView::World& world = LifeView::Now();
    const auto* const group = squad_of(object_of(squad));
    if (!world || !group)
        return -1;
    const life::Index home = LifeEvidence::Garrison(*world.rules, *world.map, *group);
    return home == life::none ? -1 : terrain_of(world, home);
}

// How gladly it goes there from where it stays, 0 not at all; -1 when the life knows one of them not.
int mark_of(const u16 terrain, const u16 squad)
{
    const life::Company* const company = LifeView::Squad(squad);
    const life::Index place = company ? LifeView::Place(terrain) : life::none;
    if (place == life::none)
        return -1;
    const life::Map& map = *LifeView::Now().map;
    int gladly = 0;
    if (company->family == life::none8)
        gladly = map.mark(place, company->community);
    else if (map.places[place].kinds & life::Kinds::Lair)
        gladly = g_squads->lair_mark;
    if (!gladly || company->place == life::none || company->place == place)
        return gladly;
    const u32 way = map.metres(company->place, place);
    const int half = g_squads->half_as_gladly;
    return way == ~0u ? 0 : std::max(1, gladly * half / (half + int(way)));
}

int place_count()
{
    const LifeView::World& world = LifeView::Now();
    return world ? int(world.map->places.size()) : 0;
}

int place_at(const int index)
{
    const LifeView::World& world = LifeView::Now();
    return world && index >= 0 ? terrain_of(world, life::Index(index)) : no_object;
}
} // namespace LifeSquads

// ---- the intents ----------------------------------------------------------------------------------------------------

namespace LifeCarry
{
Carried Carry(const Order& order, const life::intent::Go& what)
{
    using namespace LifeSquads;
    const auto* const squad = squad_of(order.object);
    const u16 terrain = terrain_of(order.world, what.goal);
    if (!squad || terrain == no_object)
        return Carried::Void;

    const Answer answer = ask_script("dead_air_x64_life.go", squad->ID, terrain);
    if (answer == Answer::Gone)
        return Carried::Void;
    if (answer != Answer::Done)
        LifeFacts::Tell(life::fact::Cannot{squad->ID, what.goal});
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Stand& what)
{
    using namespace LifeSquads;
    auto* const squad = squad_of(order.object);
    const CGameGraph& graph = ai().game_graph();
    if (!squad || squad->squad_members().empty() || !graph.valid_vertex_id(what.vertex))
        return Carried::Void;
    // An object walks by itself, and says where it is.
    if (squad->m_bOnline || squad->brain().led_by_script())
        return Carried::Done;
    const auto* const vertex = graph.vertex(what.vertex);
    StandAt(*squad, GameGraph::_GRAPH_ID(what.vertex), vertex->level_vertex_id(), vertex->level_point());
    LifeLua::Do("dead_air_x64_life_births.moved", squad->ID);
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Arrive& what)
{
    using namespace LifeSquads;
    auto* const squad = squad_of(order.object);
    const u16 terrain = terrain_of(order.world, what.place);
    const CSE_ALifeDynamicObject* const place = object_of(terrain);
    if (!squad || squad->squad_members().empty() || !place)
        return Carried::Void;

    if (!squad->m_bOnline && !squad->brain().led_by_script() && ai().game_graph().valid_vertex_id(place->m_tGraphID))
        StandAt(*squad, place->m_tGraphID, place->m_tNodeID, place->o_Position);

    const life::Time now = order.intent.time;
    const life::Time stay = what.until != life::never && what.until > now ? what.until - now : 0;
    const Answer answer = ask_script(
        "dead_air_x64_life.arrive", squad->ID, terrain, stay, HeldByScript(LifeDecisions::Decision::FarFight));
    if (answer == Answer::Gone)
        return Carried::Void;
    if (answer != Answer::Done)
        LifeFacts::Tell(life::fact::Cannot{squad->ID, what.place});
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Ask&)
{
    using namespace LifeSquads;
    const auto* const squad = squad_of(order.object);
    if (!squad)
        return Carried::Void;
    if (!squad->brain().led_by_script())
        LifeLua::Do("dead_air_x64_life.ask", squad->ID, HeldByScript(LifeDecisions::Decision::SquadGoal));
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Leave&)
{
    using namespace LifeSquads;
    if (const auto* const squad = squad_of(order.object))
    {
        if (is_owned(*squad))
            return Carried::Void;
        if (is_seen(*squad))
            return Carried::Later;
        return LifeLua::Do("dead_air_x64_life.leave", squad->ID) ? Carried::Done : Carried::Void;
    }
    const auto* const person = member_of(order.object);
    if (!person || XmsSaves::ObjectOwner(person->ID))
        return Carried::Void;
    if (is_seen(*person))
        return Carried::Later;
    return LifeLua::Do("dead_air_x64_life.leave_alone", person->ID) ? Carried::Done : Carried::Void;
}

Carried Carry(const Order& order, const life::intent::Merge& what)
{
    using namespace LifeSquads;
    const auto* const squad = squad_of(order.object);
    const auto* const into = squad_of(object_of(what.into));
    if (!squad || !into || squad == into || is_owned(*squad) || is_owned(*into))
        return Carried::Void;
    if (squad->m_bOnline != into->m_bOnline || is_seen(*squad))
        return Carried::Later;
    return ask_script("dead_air_x64_life.merge", squad->ID, into->ID) == Answer::Done ? Carried::Done : Carried::Void;
}

Carried Carry(const Order& order, const life::intent::Move& what)
{
    using namespace LifeSquads;
    const auto* const person = member_of(order.object);
    const Carried may = may_go_over(person, what.squad);
    return may == Carried::Done ? go_over(person->ID, what.squad, nullptr) : may;
}

Carried Carry(const Order& order, const life::intent::Join& what)
{
    using namespace LifeSquads;
    auto* const person = member_of(order.object);
    if (const Carried may = may_go_over(person, what.squad); may != Carried::Done)
        return may;
    if (what.community >= order.world.rules->communities.size())
        return Carried::Void;

    const shared_str community = order.world.rules->communities[what.community].name.c_str();
    shared_str section;
    if (what.squad == no_object)
    {
        const life::Person* const known = LifeView::Person(person->ID);
        section = section_of(community, known ? known->step : u8(0));
        if (!section.size())
            return Carried::Later;
    }
    if (!set_community(*person, community.c_str()))
        return Carried::Void;
    return go_over(person->ID, what.squad, section.size() ? section.c_str() : nullptr);
}
} // namespace LifeCarry

// ---- each frame -----------------------------------------------------------------------------------------------------

void LifeTurns::Squads(const LifeView::World& world, const Spent spent)
{
    using namespace LifeSquads;
    const bool foreign_turn = HeldByScript(LifeDecisions::Decision::SquadTurn);
    const bool foreign_goals = goals_are_foreign();
    for (u32 i = 0; i < g_squads->looked_at && (!i || !spent()); ++i)
    {
        const double looked_at = LifeLua::Number("dead_air_x64_life.look_at_next", -1, foreign_turn);
        if (looked_at < 0)
            break;
        const u16 id = u16(looked_at);
        const life::Index company = world.state->company_of(id);
        if (company == life::none)
            continue;
        const auto* const squad = squad_of(object_of(id));
        if (!squad)
            continue;
        const life::Company& known = world.state->companies[company];
        note_section(world, known, *squad);
        // What the life was told of who leads it and who chooses its goals is made good, if anything of it was lost.
        const bool by_script = squad->brain().led_by_script();
        if (by_script != bool(known.flags & life::Flags::Held) ||
            foreign_goals != bool(known.flags & life::Flags::Foreign))
            tell_who_leads(id, by_script, by_script ? goal_of_script(id) : known.goal);
    }
    for (u32 i = 0; i < g_squads->thoughts && !spent(); ++i)
        if (!LifeLua::Truth("dead_air_x64_life.think", false))
            break;
}

struct LifeSquadsScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeSquadsScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "life_engine")
    [
        def("squads_arrived", &LifeSquads::tell_arrived),
        def("squads_held", &LifeSquads::tell_held),
        def("squads_chose", &LifeSquads::tell_chose),
        def("squads_again", &LifeSquads::tell_again),
        def("squads_community", &LifeSquads::tell_community),
        def("squads_faction", &LifeSquads::faction_of),
        def("squads_target", &LifeSquads::target_of),
        def("squads_stays", &LifeSquads::is_staying),
        def("squads_is_held", &LifeSquads::is_held),
        def("squads_is_led_by_life", &LifeSquads::is_led_by_life),
        def("squads_garrison", &LifeSquads::garrison_of),
        def("squads_mark", &LifeSquads::mark_of),
        def("squads_places", &LifeSquads::place_count),
        def("squads_place", &LifeSquads::place_at)
    ];
}
