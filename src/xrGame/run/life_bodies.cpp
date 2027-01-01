// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "run/life_carry.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/life_death.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/character_definitions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "item/InventoryOwner.h"
#include "object/Entity.h"
#include "object/Level.h"
#include "object/visual_memory_manager.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <memory>
#include <string_view>

namespace LifeBodies
{
namespace
{
struct Pace
{
    u32 characters, sections, script_every;
    life::Time clears_after;

    void Read(const Tuning::Section& in)
    {
        in(characters, "characters", 1);
        in(sections, "sections", 1);
        in(script_every, "script_every");
        in(clears_after, "clears_after", 0, 10'000);
        clears_after *= life::hour;
    }
};
const Tuning::Table<Pace> g_bodies_pace{"engine_life_pace_bodies"};

struct Kit
{
    u32 dearer_by;

    void Read(const Tuning::Section& in) { in(dearer_by, "dearer_by", 1); }
};
const Tuning::Table<Kit> g_kit{"engine_life_kit"};

// ---- what is remembered of a life -----------------------------------------------------------------------------------

struct Piece // of what the people of a community carry
{
    int community = 0, rank = 0;
    u32 slot = 0, cost = 0;
    xr_string section;
};

struct Watch
{
    std::weak_ptr<const life::Map> map;
    u32 next_second = 0;
    life::Time moment = 0;
    bool clearing = true;

    size_t next_character = 0;
    xr_vector<Piece> pieces;
    size_t next_section = 0;
    xr_map<xr_string, xr_vector<xr_string>> squads; // the ordinary ones of the settings, by community
};
Watch s_watch;

CALifeSimulator* simulator_now() { return const_cast<CALifeSimulator*>(ai().get_alife()); }

CSE_ALifeDynamicObject* object_now(const u32 id)
{
    CALifeSimulator* const simulator = simulator_now();
    return simulator && id < 0xffff ? std::as_const(*simulator).objects().object(u16(id), true) : nullptr;
}

bool pieces_known() { return s_watch.next_character >= character_definitions().size(); }
bool squads_known() { return s_watch.next_section >= pSettings->sections().size(); }

// ---- a better kit ---------------------------------------------------------------------------------------------------

void learn_pieces(const CharacterDefinition& character)
{
    if (character.no_random || character.community == NO_COMMUNITY_INDEX)
        return;
    std::string_view rest = character.supplies;
    while (!rest.empty())
    {
        const size_t end = rest.find('\n');
        std::string_view line = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        const size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string_view::npos || line[first] == '[')
            continue;
        line.remove_prefix(first);
        const xr_string section(line.substr(0, line.find_first_of(" \t\r=,;")));
        const pcstr name = section.c_str();
        if (!pSettings->section_exist(name) || !pSettings->line_exist(name, "slot") ||
            READ_IF_EXISTS(pSettings, r_bool, name, "quest_item", false))
            continue;
        const u32 cost = READ_IF_EXISTS(pSettings, r_u32, name, "cost", 0u);
        if (!cost)
            continue;
        const auto known = std::ranges::find_if(s_watch.pieces,
            [&](const Piece& piece) { return piece.community == character.community && piece.section == section; });
        if (known != s_watch.pieces.end())
            known->rank = std::min(known->rank, int(character.rank));
        else
            s_watch.pieces.push_back(
                { character.community, int(character.rank), pSettings->r_u32(name, "slot"), cost, section });
    }
}

bool is_kept(const CSE_ALifeDynamicObject& thing)
{
    return READ_IF_EXISTS(pSettings, r_bool, thing.s_name.c_str(), "quest_item", false) ||
        CInventoryOwner::is_kept(thing);
}

// The next step above what he has, among what people of his community and of his rank carry.
const Piece* better(const int community, const int rank, const u32 slot, const u32 cost)
{
    const Piece* next = nullptr;
    const u32 dearer_than = cost + cost / g_kit->dearer_by;
    for (const Piece& piece : s_watch.pieces)
    {
        if (piece.community == community && piece.rank <= rank && piece.slot == slot && piece.cost > dearer_than &&
            (!next || piece.cost < next->cost))
            next = &piece;
    }
    return next;
}

// Of one far away: a better weapon in place of his dearest one, or a better suit when there is no such weapon.
void equip(CSE_ALifeHumanAbstract& person)
{
    CSE_ALifeTraderAbstract& standing = person;
    CALifeSimulator& simulator = person.alife();
    CSE_ALifeDynamicObject* old = nullptr;
    const Piece* next = nullptr;
    bool arms = false;
    u32 dearest = 0;
    for (const u16 id : person.children)
    {
        CSE_ALifeDynamicObject* const thing = std::as_const(simulator).objects().object(id, true);
        if (!thing)
            continue;
        auto* const weapon = smart_cast<CSE_ALifeItemWeapon*>(thing);
        const bool shoots = weapon && weapon->get_ammo_magsize();
        if (!shoots && !smart_cast<CSE_ALifeItemCustomOutfit*>(thing) && !smart_cast<CSE_ALifeItemHelmet*>(thing))
            continue;
        const pcstr section = thing->s_name.c_str();
        const u32 cost = READ_IF_EXISTS(pSettings, r_u32, section, "cost", 0u);
        if (!pSettings->line_exist(section, "slot") || (arms && !shoots) || (arms == shoots && cost <= dearest) ||
            is_kept(*thing))
            continue;
        const Piece* const found =
            better(standing.m_community_index, standing.Rank(), pSettings->r_u32(section, "slot"), cost);
        if (!found)
            continue;
        old = thing;
        next = found;
        arms = shoots;
        dearest = cost;
    }
    if (old &&
        simulator.spawn_item(next->section.c_str(), person.o_Position, person.m_tNodeID, person.m_tGraphID, person.ID))
        simulator.release(old, true);
}

// ---- what the settings and the characters offer, a few a frame ------------------------------------------------------

void learn(const LifeTurns::Spent spent)
{
    const auto& characters = character_definitions();
    for (u32 looked = 0; looked < g_bodies_pace->characters && !pieces_known() && !spent(); ++looked)
        learn_pieces(characters[s_watch.next_character++]);

    // A squad with a target or a name of its own belongs to a story.
    const auto& sections = pSettings->sections();
    for (u32 looked = 0; looked < g_bodies_pace->sections && !squads_known(); ++looked)
    {
        CInifile::Sect* const section = sections[s_watch.next_section++];
        pcstr community = nullptr;
        if (section->line_exist("faction", &community) && community && *community &&
            (section->line_exist("npc") || section->line_exist("npc_random")) && !section->line_exist("target_smart") &&
            !section->line_exist("story_id"))
            s_watch.squads[community].emplace_back(section->Name.c_str());
    }
}

// ---- another body of the same person --------------------------------------------------------------------------------

void hand_over(CSE_ALifeHumanAbstract& old, CSE_ALifeHumanAbstract& fresh)
{
    CALifeSimulator& simulator = old.alife();
    const xr_vector<u16> own = fresh.children, things = old.children;
    for (const u16 id : own)
    {
        if (CSE_ALifeDynamicObject* const thing = std::as_const(simulator).objects().object(id, true))
            simulator.release(thing, true);
    }
    for (const u16 id : things)
    {
        auto* const item = smart_cast<CSE_ALifeInventoryItem*>(std::as_const(simulator).objects().object(id, true));
        if (!item)
            continue;
        simulator.graph().detach(old, item, old.m_tGraphID);
        simulator.graph().attach(fresh, item, old.m_tGraphID);
        if (CSE_ALifeItemPDA* const pda = item->base()->cast_item_pda())
            pda->m_original_owner = fresh.ID;
    }

    CSE_ALifeTraderAbstract& from = old;
    CSE_ALifeTraderAbstract& to = fresh;
    to.SetRank(from.Rank());
    to.SetReputation(from.Reputation());
    to.m_dwMoney = from.m_dwMoney;
    to.m_character_name = from.m_character_name; // the life knows him by it
    fresh.m_flags.set(CSE_ALifeObject::flThingsHold, old.m_flags.test(CSE_ALifeObject::flThingsHold));
}

// ---- for the scripts ------------------------------------------------------------------------------------------------

// An order of a script for one who is not online; false when he is, or is dead already.
bool kill_far(const u32 id)
{
    auto* const creature = smart_cast<CSE_ALifeCreatureAbstract*>(object_now(id));
    if (!creature || creature->m_bOnline || !creature->g_Alive())
        return false;
    LifeFacts::Died(*creature, 0xffff, life::Cause::Script);
    return LifeDeath::Kill(*creature, 0xffff, life::Cause::Script, true);
}

bool is_remembered(const u32 id)
{
    auto* const creature = smart_cast<CSE_ALifeCreatureAbstract*>(object_now(id));
    const LifeView::World& world = LifeView::Now();
    return creature && world && LifeDeath::Remembered(*creature, *world.state);
}
} // namespace

// Whose hand it was is known to whoever has the killer in his sight as well, or was fighting him already.
void WhoSaw(life::fact::Fell& fell)
{
    CObjectList& objects = Level().Objects;
    const auto* const fallen = smart_cast<const CGameObject*>(objects.net_Find(fell.death.object));
    if (!fallen)
        return;
    const auto* const killer = smart_cast<const CEntityAlive*>(objects.net_Find(fell.death.killer));
    for (u32 i = 0, count = objects.o_count(); i < count; ++i)
    {
        const auto* const person = smart_cast<const CAI_Stalker*>(objects.o_get_by_iterator(i));
        if (!person || person == fallen || person == killer || !person->g_Alive())
            continue;
        const CMemoryManager& mind = person->memory();
        if (!mind.visual().visible_now(fallen))
            continue;
        const bool knows = killer && (mind.visual().visible_now(killer) || mind.enemy().selected() == killer);
        (knows ? fell.deed : fell.fall).push_back(person->ID());
    }
}
} // namespace LifeBodies

namespace LifeCarry
{
namespace
{
// False while he is between the two: his object is online and not on the level yet.
bool is_within_reach(const CSE_ALifeDynamicObject& person, CInventoryOwner*& owner)
{
    owner = person.m_bOnline ? smart_cast<CInventoryOwner*>(Level().Objects.net_Find(person.ID)) : nullptr;
    return owner || !person.m_bOnline;
}
} // namespace

Carried Carry(const Order& order, const life::intent::Die& what)
{
    auto* const creature = smart_cast<CSE_ALifeCreatureAbstract*>(order.object);
    if (!creature || !creature->g_Alive())
        return Carried::Void;

    const u16 id = creature->ID;
    if (creature->m_bOnline)
    {
        CEntity* const entity = smart_cast<CEntity*>(Level().Objects.net_Find(id));
        if (!entity)
            return Carried::Later;
        entity->KillEntity(what.killer != 0xffff && Level().Objects.net_Find(what.killer) ? what.killer : id);
        return Carried::Done;
    }

    const CALifeSimulator& simulator = creature->alife();
    if (!LifeDeath::Kill(*creature, what.killer, what.cause, what.body))
        return Carried::Void;
    // The hour of the life, not of the frame that has heard of it.
    if (what.body && std::as_const(simulator).objects().object(id, true) == creature)
        creature->m_game_death_time =
            std::min<u64>(creature->m_game_death_time, LifeView::GameTimeOf(order.intent.time));
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Hurt& what)
{
    auto* const creature = smart_cast<CSE_ALifeCreatureAbstract*>(order.object);
    if (!creature || !creature->g_Alive())
        return Carried::Void;
    // Online his health is the level's own, and it is read when he leaves it.
    if (!creature->m_bOnline)
        creature->set_health(float(std::clamp<u32>(what.health, 1, 100)) / 100.f);
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Turn& what)
{
    using namespace LifeBodies;
    auto* const old = smart_cast<CSE_ALifeHumanAbstract*>(order.object);
    const xr_vector<life::Community>& communities = order.world.rules->communities;
    if (!old || !old->g_Alive() || what.community >= communities.size())
        return Carried::Void;
    if (old->m_bOnline || !squads_known())
        return Carried::Later;
    const auto squads = s_watch.squads.find(communities[what.community].name);
    if (squads == s_watch.squads.end())
    {
        Msg("! [LIFE] No squad of the settings is of [%s]: nobody can turn into one",
            communities[what.community].name.c_str());
        return Carried::Void;
    }

    // The new body is told of before the registries are: they are to meet a person the life knows.
    const u16 before = old->ID;
    const xr_string& section = squads->second[size_t(Random.randI(s32(squads->second.size())))];
    LifeFacts::Answering(order.intent.number);
    auto* const fresh = smart_cast<CSE_ALifeHumanAbstract*>(
        object_now(u32(LifeLua::Number("dead_air_x64_life_bodies.turned", 0xffff, before, section.c_str()))));
    if (fresh)
    {
        hand_over(*old, *fresh);
        LifeFacts::Tell(life::fact::Done{ order.intent.number, order.intent.serial, fresh->ID,
            crc32(fresh->s_name.c_str(), u32(fresh->s_name.size())) });
    }
    LifeFacts::Answering(0);
    if (!fresh)
        return Carried::Void;
    LifeLua::Do("dead_air_x64_life_bodies.leave", before);
    return Carried::Done;
}

// A rank and a purse are changed by what the life counts on since it has decided it: it goes into the record first, so
// that the setters, which tell the life what others do, find nothing new in it.
Carried Carry(const Order& order, const life::intent::Rise& what)
{
    auto* const person = smart_cast<CSE_ALifeHumanAbstract*>(order.object);
    if (!person || !person->g_Alive())
        return Carried::Void;
    if (what.kit)
    {
        // Nobody changes his weapon before the eyes of the player.
        if (person->m_bOnline || !LifeBodies::pieces_known())
            return Carried::Later;
        LifeBodies::equip(*person);
        return Carried::Done;
    }
    CInventoryOwner* owner = nullptr;
    if (!is_within_reach(*person, owner))
        return Carried::Later;
    CSE_ALifeTraderAbstract& standing = *person;
    const int before = what.outright ? 0 : std::clamp(standing.Rank(), 0, 0xffff);
    const int rank = std::clamp(before + what.rank, 0, 0xffff);
    if (!what.outright)
        standing.m_rank = rank;
    standing.SetRank(rank);
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Purse& what)
{
    auto* const trader = smart_cast<CSE_ALifeTraderAbstract*>(order.object);
    if (!trader)
        return Carried::Void;
    CInventoryOwner* owner = nullptr;
    if (!is_within_reach(*order.object, owner))
        return Carried::Later;
    const auto with = [&what](const u32 had) {
        return u32(std::clamp<s64>((what.outright ? 0 : s64(had)) + what.money, 0, life::most_money));
    };
    if (!what.outright)
        trader->m_dwMoney = with(trader->m_dwMoney);
    if (owner)
        owner->set_money(with(owner->get_money()), true);
    else if (what.outright)
        trader->SetMoney(with(0));
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::Thin& what)
{
    auto* const pack = smart_cast<CSE_ALifeOnlineOfflineGroup*>(order.object);
    if (!pack)
        return Carried::Void;
    if (pack->m_bOnline)
        return Carried::Later;

    CALifeSimulator& simulator = pack->alife();
    xr_vector<u16> beasts;
    for (const auto& [id, member] : pack->squad_members())
        beasts.push_back(id);
    // The pack goes with its last beast: nothing is asked of it from here on.
    for (size_t left = beasts.size(); left > what.count; --left)
    {
        if (auto* const beast = smart_cast<CSE_ALifeCreatureAbstract*>(
                std::as_const(simulator).objects().object(beasts[left - 1], true)))
            LifeDeath::Kill(*beast, 0xffff, what.cause, true);
    }
    return Carried::Done;
}
} // namespace LifeCarry

namespace LifeTurns
{
void Bodies(const LifeView::World& world, const Spent spent)
{
    using namespace LifeBodies;
    if (!world || !world.rules || !world.map || !simulator_now())
        return;

    if (s_watch.map.lock() != world.map)
    {
        s_watch = Watch{};
        s_watch.map = world.map;
        s_watch.moment = LifeView::Moment();
        LifeLua::Do("dead_air_x64_life_bodies.begin");
    }
    if (Device.dwTimeGlobal >= s_watch.next_second)
    {
        s_watch.next_second = Device.dwTimeGlobal + g_bodies_pace->script_every;
        LifeLua::Do("dead_air_x64_life_bodies.turn");
    }
    learn(spent);

    const life::Time now = LifeView::Moment();
    if (life::day_of(now) != life::day_of(s_watch.moment) ||
        life::since(now, s_watch.moment) > g_bodies_pace->clears_after)
        s_watch.clearing = true;
    s_watch.moment = now;
    if (s_watch.clearing && !spent())
        s_watch.clearing = LifeDeath::ClearBodies(*world.rules, *world.state);
}
} // namespace LifeTurns

struct LifeBodiesExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeBodiesExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "life_engine")
    [
        def("bodies_kill", &LifeBodies::kill_far),
        def("bodies_remembered", &LifeBodies::is_remembered),
        def("bodies_is_base", &LifeDecisions::IsBase)
    ];
}
