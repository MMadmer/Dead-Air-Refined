// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/relation_registry.h"

#include "player/Actor.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_registry_container.h"
#include "alife/alife_simulator.h"
#include "alife/life_facts.h"
#include "creature/enemy_manager.h"
#include "base/factions.h"
#include "object/group_hierarchy_holder.h"
#include "creature/memory_manager.h"
#include "base/relation_rules.h"
#include "base/relations.h"
#include "object/seniority_hierarchy_holder.h"
#include "object/squad_hierarchy_holder.h"
#include "object/team_hierarchy_holder.h"
#include "xrScriptEngine/script_engine.hpp"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_simulator_base.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "object/character_info.h"
#include "xrCore/Tuning.h"

namespace
{
struct RelationMarks
{
    shared_str friendly, neutral, enemy, dead;

    void Read(const Tuning::Section& in)
    {
        in(friendly, "friend");
        in(neutral, "neutral");
        in(enemy, "enemy");
        in(dead, "dead");
    }
};
const Tuning::Table<RelationMarks> g_relation_marks{"engine_map_marks"};

// Of a level that runs without the simulation.
std::unique_ptr<Relations> g_level_relations;

Relations& relations()
{
    if (g_ai_space && ai().get_alife())
        return ai().alife().registry<Relations>();
    if (!g_level_relations)
        g_level_relations = std::make_unique<Relations>();
    return *g_level_relations;
}

struct Fight
{
    u16 attacker, defender;
    u32 last_hit;
    u32 attack_counted{}; // when the attack last changed the relations
};

xr_vector<Fight> g_fights;

Fight* fight_of(u16 attacker)
{
    const auto found = std::ranges::find(g_fights, attacker, &Fight::attacker);
    return found != g_fights.end() ? &*found : nullptr;
}

// Those around the one it was done to, his community and the reputation of who did it answer to a deed.
void judge(CAI_Stalker& to, const CEntityAlive& from, CInventoryOwner& doer, const RelationRules::Deed& deed,
    ALife::ERelationType relation, bool is_resented, u16 except = u16(-1))
{
    const RelationRules::Change& change = deed.by_relation[relation];
    if (change.goodwill && is_resented)
    {
        const auto& group = Level().seniority_holder().team(to.g_Team()).squad(to.g_Squad()).group(to.g_Group());
        for (const CEntity* member : group.members())
        {
            if (member->ID() != except)
                RELATION_REGISTRY::ChangeGoodwill(member->ID(), from.ID(), change.goodwill);
        }
        if (const int goodwill = int(to.Sympathy() * float(deed.community)))
            RELATION_REGISTRY::ChangeCommunityGoodwill(to.Community(), from.ID(), goodwill);
    }
    if (change.reputation)
        doer.ChangeReputation(change.reputation);
}

// Whether the one who is attacked is fighting an enemy of the player: then the player's hit may be a stray one.
bool is_in_danger(const CAI_Stalker& attacked, const CInventoryOwner& player)
{
    const CEntityAlive* enemy = attacked.memory().enemy().selected();
    const CInventoryOwner* person = enemy && enemy->human_being() ? smart_cast<const CInventoryOwner*>(enemy) : nullptr;
    return person && RELATION_REGISTRY::GetRelationType(person, &player) == ALife::eRelationTypeEnemy;
}
} // namespace

RELATION_REGISTRY::Person::Person(const CInventoryOwner* owner)
    : Person(owner->object_id(), owner->Community(), owner->CharacterInfo().Rank().index(), owner->CharacterInfo().Reputation().index())
{
}

RELATION_REGISTRY::Person::Person(CSE_ALifeTraderAbstract* trader)
    : Person(trader->object_id(), trader->Community(), factions().ranks.step(trader->Rank()), factions().reputations.step(trader->Reputation()))
{
}

CHARACTER_GOODWILL RELATION_REGISTRY::GetAttitude(const Person& from, const Person& to)
{
    CHARACTER_GOODWILL attitude = GetGoodwill(from.id, to.id) + factions().reputations.relation(from.reputation, to.reputation) +
        factions().ranks.relation(from.rank, to.rank);
    if (from.community != NO_COMMUNITY_INDEX)
        attitude += GetCommunityGoodwill(from.community, to.id) + GetCommunityRelation(from.community, to.community);
    return attitude;
}

ALife::ERelationType RELATION_REGISTRY::GetRelationType(const Person& from, const Person& to)
{
    return TypeOf(GetAttitude(from, to));
}

ALife::ERelationType RELATION_REGISTRY::TypeOf(const CHARACTER_GOODWILL attitude)
{
    if (attitude == NO_GOODWILL)
        return ALife::eRelationTypeNeutral;
    if (attitude < relation_rules().neutral_from)
        return ALife::eRelationTypeEnemy;
    return attitude < relation_rules().friend_from ? ALife::eRelationTypeNeutral : ALife::eRelationTypeFriend;
}

void RELATION_REGISTRY::SetRelationType(const Person& from, const Person& to, ALife::ERelationType relation)
{
    const auto& goodwill = relation_rules().goodwill;
    if (relation < goodwill.size())
        SetGoodwill(from.id, to.id, goodwill[relation]);
}

CHARACTER_GOODWILL RELATION_REGISTRY::GetGoodwill(u16 from, u16 to) { return relations().person(from, to); }

void RELATION_REGISTRY::SetGoodwill(u16 from, u16 to, CHARACTER_GOODWILL goodwill)
{
    relations().set_person(from, to, relation_rules().person.apply(goodwill));
}

void RELATION_REGISTRY::ChangeGoodwill(u16 from, u16 to, CHARACTER_GOODWILL delta)
{
    SetGoodwill(from, to, GetGoodwill(from, to) + delta);
}

void RELATION_REGISTRY::ForceSetGoodwill(u16 from, u16 to, CHARACTER_GOODWILL goodwill)
{
    const auto trader = [](u16 id) { return smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(id)); };
    const CSE_ALifeTraderAbstract* from_trader = trader(from);
    const CSE_ALifeTraderAbstract* to_trader = trader(to);
    if (!from_trader || !to_trader)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "RELATION_REGISTRY::ForceSetGoodwill  : cannot convert obj to CSE_ALifeTraderAbstract!");
        return;
    }
    relations().set_person(from, to,
        goodwill - GetCommunityGoodwill(from_trader->Community(), to) - GetCommunityRelation(from_trader->Community(), to_trader->Community()));
}

CHARACTER_GOODWILL RELATION_REGISTRY::GetCommunityGoodwill(CHARACTER_COMMUNITY_INDEX from, u16 to)
{
    return relations().community(from, to);
}

void RELATION_REGISTRY::SetCommunityGoodwill(CHARACTER_COMMUNITY_INDEX from, u16 to, CHARACTER_GOODWILL goodwill)
{
    relations().set_community(from, to, relation_rules().community.apply(goodwill));
}

void RELATION_REGISTRY::ChangeCommunityGoodwill(CHARACTER_COMMUNITY_INDEX from, u16 to, CHARACTER_GOODWILL delta)
{
    SetCommunityGoodwill(from, to, GetCommunityGoodwill(from, to) + delta);
}

CHARACTER_GOODWILL RELATION_REGISTRY::GetCommunityRelation(CHARACTER_COMMUNITY_INDEX from, CHARACTER_COMMUNITY_INDEX to)
{
    return factions().communities.relation(from, to);
}

void RELATION_REGISTRY::SetCommunityRelation(CHARACTER_COMMUNITY_INDEX from, CHARACTER_COMMUNITY_INDEX to, CHARACTER_GOODWILL goodwill)
{
    if (goodwill != GetCommunityRelation(from, to))
        LifeFacts::Related(from, to, goodwill);
    factions().communities.set_relation(from, to, goodwill);
}

const shared_str& RELATION_REGISTRY::GetSpotName(ALife::ERelationType relation)
{
    switch (relation)
    {
    case ALife::eRelationTypeFriend: return g_relation_marks->friendly;
    case ALife::eRelationTypeEnemy:
    case ALife::eRelationTypeWorstEnemy: return g_relation_marks->enemy;
    default: return g_relation_marks->neutral;
    }
}

const shared_str& RELATION_REGISTRY::GetDeadSpotName()
{
    return g_relation_marks->dead;
}

void RELATION_REGISTRY::Action(CEntityAlive* from, CEntityAlive* to, ERelationAction action)
{
    CInventoryOwner* doer = smart_cast<CInventoryOwner*>(from);
    if (!doer || from->cast_base_monster())
        return;

    const RelationRules& rules = relation_rules();
    const bool is_player = smart_cast<CActor*>(from);
    const CAI_Stalker* stalker_doer = smart_cast<CAI_Stalker*>(from);
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(to);
    ALife::ERelationType relation = ALife::eRelationTypeDummy;
    if (stalker)
    {
        stalker->m_actor_relation_flags.set(action, TRUE);
        relation = GetRelationType(stalker, doer);
    }

    switch (action)
    {
    case ATTACK:
        if (is_player)
        {
            Fight* fight = fight_of(from->ID());
            if (!fight || Device.dwTimeGlobal - fight->attack_counted < rules.attack_pause)
                return;
            fight->attack_counted = Device.dwTimeGlobal;

            // Whoever attacks an attacker helps the one who defends himself.
            if (const Fight* other = fight_of(to->ID()))
            {
                CAI_Stalker* helped = smart_cast<CAI_Stalker*>(Level().Objects.net_Find(other->defender));
                if (helped)
                    Action(from, helped, stalker ? FIGHT_HELP_HUMAN : FIGHT_HELP_MONSTER);
            }
        }
        // Stalkers forgive each other: their hits on each other are taken for accidents.
        if (stalker)
            judge(*stalker, *from, *doer, is_player && is_in_danger(*stalker, *doer) ? rules.attack_in_danger : rules.attack, relation,
                !stalker_doer);
        break;

    case KILL:
        if (stalker)
        {
            const bool is_of_his_own = stalker_doer && stalker_doer->Community() == stalker->Community();
            judge(*stalker, *from, *doer, rules.kill, relation, !is_of_his_own, stalker->ID());
            if (const int points = factions().kill_points(stalker->CharacterInfo().Rank().index()))
                doer->ChangeRank(points);
        }
        break;

    case FIGHT_HELP_HUMAN:
    case FIGHT_HELP_MONSTER:
        if (stalker && stalker->g_Alive())
            judge(*stalker, *from, *doer, rules.help, relation, true);
        break;

    default: break;
    }
}

void RELATION_REGISTRY::FightRegister(u16 attacker, u16 defender)
{
    const u32 now = Device.dwTimeGlobal;
    std::erase_if(g_fights, [now](const Fight& fight) { return now - fight.last_hit > relation_rules().fight_memory; });

    const auto known = std::ranges::find_if(g_fights,
        [=](const Fight& fight) { return fight.attacker == attacker && fight.defender == defender; });
    if (known != g_fights.end())
        known->last_hit = now;
    else
        g_fights.push_back({attacker, defender, now});
}

void RELATION_REGISTRY::Reset()
{
    const xr_vector<RelationTable::Change> changes = factions().communities.changes();
    factions().communities.forget_changes();
    for (const RelationTable::Change& change : changes)
        LifeFacts::Related(change.from, change.to, GetCommunityRelation(change.from, change.to));
    relations().clear();
    g_fights.clear();
}

void RELATION_REGISTRY::ForgetPeople(const CHARACTER_COMMUNITY_INDEX community)
{
    if (!ai().get_alife())
        return;
    relations().forget_people([&](const u16 id) {
        const auto* person = smart_cast<const CSE_ALifeTraderAbstract*>(ai().alife().objects().object(id, true));
        return person && person->Community() == community;
    });
}

void RELATION_REGISTRY::ForgetLevel()
{
    g_fights.clear();
    g_level_relations.reset();
}
