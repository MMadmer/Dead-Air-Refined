// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/life_facts.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_group_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/life_evidence.h"
#include "alife/life_map.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"

#include <cmath>
#include <iterator>
#include <utility>

namespace LifeFacts
{
namespace
{
using life::fact::PersonHere;
using life::fact::SquadHere;

constexpr u16 no_object = 0xffff;

struct Ledger
{
    bool open = false;
    Eyes eyes = nullptr;
    // Whoever came is a fact with nothing but his number until the facts are asked for: at the registration a squad has
    // nobody in it and a person has no squad.
    xr_vector<life::Fact> waiting;
    xr_vector<SquadHere> deserted; // squads that still have nobody in them

    u32 intent = 0;                 // of the birth that runs
    xr_vector<u16> answers, people; // who was registered since

    bool goals_are_foreign = false;
    xr_vector<u16> with_the_player; // squads, by number
    std::optional<life::Fact> speed; // of the Zone, the last that was told

    u32 releases = 0;
    xr_vector<u32> released; // by the number: what the count stood at when it was let go
};
Ledger s_ledger;

// Before the first state is there nobody knows the hour: the fact counts as of the moment it is entered at.
life::Time moment()
{
    const life::Time now = LifeView::Moment();
    return now == life::never ? 0 : now;
}

CSE_ALifeDynamicObject* object_now(const u16 id) { return ai().alife().objects().object(id, true); }

// A member that was freed under the squad is no member.
CSE_ALifeMonsterAbstract* living(CSE_ALifeMonsterAbstract* const member)
{
    return CSE_Abstract::is_live_object(member) && member->g_Alive() ? member : nullptr;
}

bool has_somebody(const CSE_ALifeOnlineOfflineGroup& squad)
{
    for (const auto& [id, member] : squad.squad_members())
        if (living(member))
            return true;
    return false;
}

// ---- descriptions ---------------------------------------------------------------------------------------------------

SquadHere describe(const LifeView::World& world, CSE_ALifeOnlineOfflineGroup& squad)
{
    SquadHere here = LifeEvidence::Squad(*world.rules, *world.map, squad);
    u32 flags = here.flags;
    if (s_ledger.goals_are_foreign)
        flags |= life::Flags::Foreign;
    if (std::ranges::binary_search(s_ledger.with_the_player, squad.ID))
        flags |= life::Flags::Player;
    here.flags = u16(flags);
    return here;
}

bool is_unsaid(const SquadHere& here) { return !here.section; }
bool is_unsaid(const PersonHere& here) { return !here.section; }

// False when there is nothing to say of it now.
bool say(const LifeView::World& world, SquadHere& here)
{
    auto* const squad = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object_now(here.object));
    if (!squad)
        return false;
    if (!has_somebody(*squad))
    {
        const auto known = std::ranges::find(s_ledger.deserted, here.object, &SquadHere::object);
        if (known == s_ledger.deserted.end())
            s_ledger.deserted.push_back(here);
        else
            known->answers = std::max(known->answers, here.answers);
        return false;
    }
    const u32 answers = here.answers;
    here = describe(world, *squad);
    here.answers = answers;
    return true;
}

bool say(const LifeView::World& world, PersonHere& here)
{
    auto* const person = smart_cast<CSE_ALifeHumanAbstract*>(object_now(here.object));
    if (!person || !person->g_Alive())
        return false;
    const u16 evidence = here.evidence; // (Newborn)
    here = LifeEvidence::Person(*world.rules, *world.map, *person);
    here.evidence = u16(here.evidence | evidence);
    return true;
}

void describe_waiting()
{
    const LifeView::World& world = LifeView::Now();
    if (!world.rules || !world.map)
        return;

    // Squads that have found their people come before them.
    xr_vector<life::Fact> facts;
    for (SquadHere& here : std::exchange(s_ledger.deserted, {}))
        if (say(world, here))
            facts.push_back({ moment(), std::move(here) });

    const bool has_unsaid = std::ranges::any_of(s_ledger.waiting, [](const life::Fact& fact) {
        const auto* const squad = std::get_if<SquadHere>(&fact.what);
        const auto* const person = std::get_if<PersonHere>(&fact.what);
        return squad ? is_unsaid(*squad) : person && is_unsaid(*person);
    });
    if (facts.empty() && !has_unsaid)
        return;
    facts.reserve(facts.size() + s_ledger.waiting.size());
    xr_vector<u16> described; // as they are by now: what they have gained until then is in it
    for (life::Fact& fact : s_ledger.waiting)
    {
        auto* const squad = std::get_if<SquadHere>(&fact.what);
        auto* const person = std::get_if<PersonHere>(&fact.what);
        if (squad && is_unsaid(*squad) && !say(world, *squad))
            continue;
        if (person && is_unsaid(*person))
        {
            if (!say(world, *person))
                continue;
            described.push_back(person->object);
        }
        facts.push_back(std::move(fact));
    }
    if (!described.empty())
        std::erase_if(facts, [&described](const life::Fact& fact) {
            const auto* const gained = std::get_if<life::fact::Gained>(&fact.what);
            return gained && std::ranges::contains(described, gained->object);
        });
    s_ledger.waiting = std::move(facts);
}

// Whether a squad that is still to be told of comes of this intent.
bool is_answered(const u32 intent)
{
    return std::ranges::contains(s_ledger.deserted, intent, &SquadHere::answers) ||
        std::ranges::any_of(s_ledger.waiting, [intent](const life::Fact& fact) {
            const auto* const squad = std::get_if<SquadHere>(&fact.what);
            return squad && squad->answers == intent;
        });
}

// ---- where and how --------------------------------------------------------------------------------------------------

life::Index vertex_of(const life::Map* const map, const u32 vertex)
{
    return map && vertex < map->vertices.size() ? life::Index(vertex) : life::none;
}

void tell_of_body(const CSE_ALifeHumanAbstract& person)
{
    Tell(life::fact::Body{ person.ID, u8(std::clamp(int(std::ceil(person.get_health() * 100.f)), 1, 100)) });
}

bool is_community(const int index)
{
    const auto& rules = LifeView::Now().rules;
    return rules && index >= 0 && size_t(index) < rules->communities.size();
}

// Whether an emission is at work where the player is.
bool hazard_rages()
{
    const auto& state = LifeView::Now().state;
    return state && std::ranges::any_of(state->hazards, [](const life::HazardState& hazard) {
        return hazard.followed && hazard.phase == life::HazardPhase::Rages;
    });
}
} // namespace

void Tell(life::fact::Any what)
{
    if (!s_ledger.open)
        return;
    if (const auto* const speed = std::get_if<life::fact::Speed>(&what))
        s_ledger.speed = life::Fact{ moment(), *speed };
    s_ledger.waiting.push_back({ moment(), std::move(what) });
}

s32 SpeedToBe(const life::State& state)
{
    const auto& told = s_ledger.speed;
    return told && told->time + life::minute >= state.now ? std::get<life::fact::Speed>(told->what).speed :
                                                            state.clock.speed;
}

// ---- what the registries see ----------------------------------------------------------------------------------------

void Registered(CSE_ALifeDynamicObject& object)
{
    if (!s_ledger.open)
        return;
    if (smart_cast<CSE_ALifeOnlineOfflineGroup*>(&object))
    {
        if (s_ledger.intent)
            s_ledger.answers.push_back(object.ID);
        else
            Tell(SquadHere{ .object = object.ID });
    }
    else if (smart_cast<CSE_ALifeHumanAbstract*>(&object))
    {
        if (s_ledger.intent)
            s_ledger.people.push_back(object.ID);
        else
            Tell(PersonHere{ .object = object.ID });
    }
}

void Released(CSE_ALifeDynamicObject& object)
{
    if (!s_ledger.open)
        return;
    const u16 id = object.ID;
    s_ledger.released[id] = ++s_ledger.releases;
    if (!smart_cast<CSE_ALifeOnlineOfflineGroup*>(&object) && !smart_cast<CSE_ALifeHumanAbstract*>(&object))
        return;

    // Whoever was not described yet cannot be any more, and his number may have another owner by then.
    u32 answered = 0;
    const auto is_it = [id, &answered](const SquadHere& here) {
        if (here.object != id)
            return false;
        answered = std::max(answered, here.answers);
        return true;
    };
    std::erase(s_ledger.answers, id);
    std::erase(s_ledger.people, id);
    std::erase_if(s_ledger.deserted, is_it);
    std::erase_if(s_ledger.waiting, [id, &is_it](const life::Fact& fact) {
        const auto* const squad = std::get_if<SquadHere>(&fact.what);
        const auto* const person = std::get_if<PersonHere>(&fact.what);
        return squad ? is_unsaid(*squad) && is_it(*squad) : person && is_unsaid(*person) && person->object == id;
    });
    // A birth is answered by a squad or by the word that there is none.
    if (answered && !is_answered(answered))
        Tell(life::fact::Void{ answered });
    Tell(life::fact::Gone{ id });
}

void Died(CSE_ALifeDynamicObject& object, const u16 killer, const life::Cause cause)
{
    if (!s_ledger.open)
        return;
    const auto* const creature = smart_cast<const CSE_ALifeMonsterAbstract*>(&object);
    if (!creature)
        return;

    life::fact::Died died;
    died.object = creature->ID;
    died.squad = creature->m_group_id;
    died.killer = killer;
    if (killer && killer != no_object)
    {
        if (const auto* const by = smart_cast<const CSE_ALifeMonsterAbstract*>(object_now(killer)))
            died.killers = by->m_group_id;
    }
    else
        died.killers = killer;

    // Online it is the squad that is kept at the vertex they walk by.
    const life::Map* const map = LifeView::Now().map.get();
    const auto* const squad = creature->m_bOnline ?
        smart_cast<const CSE_ALifeOnlineOfflineGroup*>(object_now(creature->m_group_id)) :
        nullptr;
    died.vertex = vertex_of(map, creature->m_tGraphID);
    if (died.vertex == life::none && squad)
        died.vertex = vertex_of(map, squad->m_tGraphID);
    if (map)
        died.place = LifeMap::PlaceAt(*map, died.vertex, creature->o_Position);
    died.cause = cause == life::Cause::Unknown && creature->m_bOnline && hazard_rages() ? life::Cause::Hazard : cause;
    if (!creature->m_bOnline)
        return Tell(died);
    life::fact::Fell fell{ died };
    s_ledger.eyes(fell);
    Tell(std::move(fell));
}

void Switched(CSE_ALifeDynamicObject& object, const bool online)
{
    if (!s_ledger.open)
        return;
    if (auto* const squad = smart_cast<CSE_ALifeOnlineOfflineGroup*>(&object))
    {
        Tell(life::fact::At{ squad->ID, vertex_of(LifeView::Now().map.get(), squad->m_tGraphID), online });
        if (online)
            return;
        for (const auto& [id, member] : squad->squad_members())
            if (auto* const person = smart_cast<CSE_ALifeHumanAbstract*>(living(member)))
                tell_of_body(*person);
    }
    else if (auto* const person = online ? nullptr : smart_cast<CSE_ALifeHumanAbstract*>(&object);
        person && person->m_group_id == no_object && person->g_Alive())
        tell_of_body(*person);
}

void Paid(const u16 object, const u32 had, const u32 has)
{
    const auto sum = [](const u32 money) { return s32(std::min<s64>(money, life::most_money)); };
    if (const s32 money = sum(has) - sum(had); money && object)
        Tell(life::fact::Gained{ .object = object, .money = money });
}

// As a person is described: a life has no rank below nothing.
void Ranked(const u16 object, const int was, const int is)
{
    if (const s32 rank = std::clamp(is, 0, 0xffff) - std::clamp(was, 0, 0xffff); rank && object)
        Tell(life::fact::Gained{ .object = object, .rank = rank });
}

void Joined(const u16 object, const int community)
{
    if (object && is_community(community))
        Tell(life::fact::Community{ object, u8(community) });
}

void Related(const int from, const int to, const int relation)
{
    if (is_community(from) && is_community(to))
        Tell(life::fact::Relations{ u8(from), u8(to), s16(std::clamp(relation, -32768, 32767)) });
}

void Moved(CSE_ALifeOnlineOfflineGroup& squad)
{
    if (s_ledger.open)
        Tell(life::fact::At{ squad.ID, vertex_of(LifeView::Now().map.get(), squad.m_tGraphID), bool(squad.m_bOnline) });
}

// ---- births ---------------------------------------------------------------------------------------------------------

void Answering(const u32 intent)
{
    const u32 answered = std::exchange(s_ledger.intent, intent);
    xr_vector<u16> squads = std::exchange(s_ledger.answers, {}), people = std::exchange(s_ledger.people, {});
    if (!answered)
        return;
    const auto tell_people = [&people](const u16 squad, const u32 evidence) {
        std::erase_if(people, [&](const u16 id) {
            const auto* const person = smart_cast<const CSE_ALifeHumanAbstract*>(object_now(id));
            if (person && squad != no_object && person->m_group_id != squad)
                return false;
            if (person)
                Tell(PersonHere{ .object = id, .evidence = u16(evidence) });
            return true;
        });
    };
    for (const u16 squad : squads)
    {
        Tell(SquadHere{ .object = squad, .answers = answered });
        tell_people(squad, life::fact::Evidence::Newborn);
    }
    tell_people(no_object, 0);
}

const xr_vector<u16>& Answers() { return s_ledger.answers; }

// ---- the host -------------------------------------------------------------------------------------------------------

void Open(const Eyes eyes)
{
    s_ledger = {};
    s_ledger.eyes = eyes;
    s_ledger.released.assign(0x10000, 0);
    s_ledger.open = true;
}

void Close() { s_ledger = {}; }
bool IsOpen() { return s_ledger.open; }

void Take(xr_vector<life::Fact>& facts)
{
    describe_waiting();
    if (facts.empty())
        facts.swap(s_ledger.waiting);
    else
        std::ranges::move(s_ledger.waiting, std::back_inserter(facts));
    s_ledger.waiting.clear();
}

const xr_vector<life::Fact>& Waiting()
{
    describe_waiting();
    return s_ledger.waiting;
}

xr_vector<u32> Deserted()
{
    describe_waiting();
    xr_vector<u32> intents;
    for (const SquadHere& here : s_ledger.deserted)
        if (here.answers)
            intents.push_back(here.answers);
    return intents;
}

void Census(xr_vector<life::Fact>& facts)
{
    const LifeView::World& world = LifeView::Now();
    if (!world.rules || !world.map)
        return;
    const CALifeSimulator& alife = ai().alife();
    for (const auto& [id, squad] : alife.groups().objects())
    {
        if (!has_somebody(*squad))
        {
            s_ledger.deserted.push_back({ .object = id });
            continue;
        }
        facts.push_back({ 0, describe(world, *squad) });
        for (const auto& [number, member] : squad->squad_members())
            if (auto* const person = smart_cast<CSE_ALifeHumanAbstract*>(living(member)))
                facts.push_back({ 0, LifeEvidence::Person(*world.rules, *world.map, *person) });
    }
    for (const auto& [id, object] : alife.objects().objects())
    {
        auto* const person = smart_cast<CSE_ALifeHumanAbstract*>(object);
        if (person && person->m_group_id == no_object && person->g_Alive())
            facts.push_back({ 0, LifeEvidence::Person(*world.rules, *world.map, *person) });
    }
}

u32 Releases() { return s_ledger.releases; }

bool GoneSince(const u16 object, const u32 releases)
{
    return s_ledger.open && object != no_object && s_ledger.released[object] > releases;
}

void Led(const bool goals_are_foreign, xr_vector<u16> with_the_player)
{
    if (!s_ledger.open)
        return;
    std::ranges::sort(with_the_player);
    if (goals_are_foreign == s_ledger.goals_are_foreign && with_the_player == s_ledger.with_the_player)
        return;

    const bool everybody = goals_are_foreign != s_ledger.goals_are_foreign;
    const xr_vector<u16> before = std::exchange(s_ledger.with_the_player, std::move(with_the_player));
    s_ledger.goals_are_foreign = goals_are_foreign;
    for (const auto& [id, squad] : ai().alife().groups().objects())
        if (everybody ||
            std::ranges::binary_search(before, id) != std::ranges::binary_search(s_ledger.with_the_player, id))
            Tell(SquadHere{ .object = id });
}
} // namespace LifeFacts
