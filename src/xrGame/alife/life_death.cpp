// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "alife/life_death.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_group_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrCore/Tuning.h"
#include "xrLife/Amounts.h"
#include "xrScriptEngine/script_function.hpp"

#include <algorithm>
#include <tuple>

namespace LifeDeath
{
namespace
{
// configs\engine\life_bodies.ltx
struct Bodies
{
    u32 looked_at, released;
    life::Time same_death;
    float apart;

    void Read(const Tuning::Section& in)
    {
        in(looked_at, "looked_at", 1);
        in(released, "released", 1);
        life::read_time(in, same_death, "same_death", life::minute);
        in(apart, "apart", 0);
    }
};
const Tuning::Table<Bodies> g_bodies{"engine_life_bodies"};

// ---- dying ----------------------------------------------------------------------------------------------------------

// Whoever falls in one fight far away stands at one point: the bodies are not to lie in each other.
void lay_apart(CSE_ALifeCreatureAbstract& dead, CALifeSimulator& simulator)
{
    const auto& there = simulator.graph().objects()[dead.m_tGraphID].objects().objects();
    const auto taken = [&](const Fvector& at)
    {
        return std::ranges::any_of(there,
            [&](const auto& entry)
            {
                const auto* const other = smart_cast<const CSE_ALifeCreatureAbstract*>(entry.second);
                return other && other != &dead && !other->g_Alive() &&
                    other->o_Position.distance_to_sqr(at) < g_bodies->apart * g_bodies->apart;
            });
    };
    if (!taken(dead.o_Position))
        return;

    CGameGraph::const_spawn_iterator point, end;
    ai().game_graph().begin_spawn(dead.m_tGraphID, point, end);
    const GameGraph::CLevelPoint* nearest = nullptr;
    for (; point != end; ++point)
    {
        if (nearest && dead.o_Position.distance_to_sqr(point->level_point()) >=
            dead.o_Position.distance_to_sqr(nearest->level_point()))
            continue;
        if (!taken(point->level_point()))
            nearest = point;
    }
    if (!nearest)
        return;
    dead.o_Position = nearest->level_point();
    dead.m_tNodeID = nearest->level_vertex_id();
    dead.m_fDistance = nearest->distance();
}

// ---- old bodies -----------------------------------------------------------------------------------------------------

bool speaks_of_death(const life::Entry& entry)
{
    using enum life::EntryKind;
    return entry.flags & life::EntryFlags::Kept &&
        (entry.kind == Killed || entry.kind == Lost || entry.kind == FoundDead);
}

bool speaks_of(const life::Entry& entry, const life::Index vertex, const life::Time moment)
{
    return entry.vertex == vertex && (entry.time > moment ? entry.time - moment : moment - entry.time) <=
        g_bodies->same_death;
}

struct Body
{
    u16 object = 0xffff;
    GameGraph::_GRAPH_ID vertex{};
    life::Index level = life::none;
    bool remembered = false;
    u64 died = 0;
};

// One look at everybody who lies somewhere: first all are found, a few objects a call, then those too many are let go.
struct Look
{
    u64 seed = 0;
    s64 origin = 0;
    bool on = false;
    bool chosen = false;
    u16 after = 0; // the last number looked at; 0 is the player's
    xr_vector<Body> bodies;
};
Look s_look;

// Something of a quest, or known to a script by its name.
bool wanted(const CSE_ALifeDynamicObject& object)
{
    if (object.m_story_id != INVALID_STORY_ID ||
        READ_IF_EXISTS(pSettings, r_bool, object.s_name.c_str(), "quest_item", false))
        return true;
    static CScriptFunction<bool> wanted_by_scripts("dead_air_x64_life_bodies.wanted");
    return wanted_by_scripts.find() && wanted_by_scripts(u32(object.ID));
}

CSE_ALifeCreatureAbstract* far_body(CSE_ALifeDynamicObject* object)
{
    // Without a time of death it was laid there by the author of the level.
    auto* const creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    return creature && creature->ID && !creature->g_Alive() && !creature->m_bOnline && creature->m_game_death_time ?
        creature :
        nullptr;
}

// True when the last object was reached.
bool find_bodies(Look& look, const CALifeSimulator& simulator, const life::Map& map)
{
    const auto& objects = std::as_const(simulator).objects().objects();
    auto it = objects.upper_bound(look.after);
    for (u32 looked = 0; it != objects.end() && looked < g_bodies->looked_at; ++it, ++looked)
    {
        look.after = it->first;
        const CSE_ALifeCreatureAbstract* const body = far_body(it->second);
        if (!body || !ai().game_graph().valid_vertex_id(body->m_tGraphID))
            continue;
        look.bodies.push_back({ body->ID, body->m_tGraphID,
            body->m_tGraphID < map.vertices.size() ? map.vertices[body->m_tGraphID].level : life::none, false,
            body->m_game_death_time });
    }
    return it == objects.end();
}

// Leaves in the list whoever goes, the first of them at its end.
void choose(Look& look, const life::Limit& limit, const life::State& state)
{
    xr_vector<const life::Entry*> deaths;
    for (const life::Entry& entry : state.journal)
    {
        if (speaks_of_death(entry))
            deaths.push_back(&entry);
    }
    for (Body& body : look.bodies)
    {
        const life::Time moment = LifeView::MomentOf(body.died);
        body.remembered = std::ranges::any_of(deaths,
            [&](const life::Entry* entry) { return speaks_of(*entry, body.vertex, moment); });
    }

    // Whoever stays is counted first: the remembered, then the others, the latest dead before the earlier ones.
    std::ranges::sort(look.bodies, [](const Body& a, const Body& b)
        { return std::tuple(b.remembered, b.died, b.object) < std::tuple(a.remembered, a.died, a.object); });
    const life::Time now = LifeView::Moment();
    xr_map<GameGraph::_GRAPH_ID, u32> at_place;
    xr_map<life::Index, u32> on_level;
    std::erase_if(look.bodies,
        [&](const Body& body)
        {
            u32& here = at_place[body.vertex];
            u32& around = on_level[body.level];
            const bool stays = life::since(now, LifeView::MomentOf(body.died)) < limit.body_lies &&
                here < limit.bodies_at_place && around < limit.bodies_on_level;
            if (stays)
                ++here, ++around;
            return stays;
        });
}

void let_go(Look& look, CALifeSimulator& simulator)
{
    for (u32 released = 0; !look.bodies.empty() && released < g_bodies->released;)
    {
        const Body gone = look.bodies.back();
        look.bodies.pop_back();
        CSE_ALifeCreatureAbstract* const body = far_body(std::as_const(simulator).objects().object(gone.object, true));
        if (!body || body->m_game_death_time != gone.died || wanted(*body))
            continue;
        const bool kept = std::ranges::any_of(body->children,
            [&](const ALife::_OBJECT_ID id)
            {
                const CSE_ALifeDynamicObject* const thing = std::as_const(simulator).objects().object(id, true);
                return thing && wanted(*thing);
            });
        if (kept)
            continue;
        simulator.release(body, true);
        ++released;
    }
}
} // namespace

bool Kill(CSE_ALifeCreatureAbstract& creature, const u16 killer, const life::Cause cause, const bool leaves_body)
{
    if (!creature.g_Alive() || creature.m_bOnline)
        return false;

    using enum life::Cause;
    CALifeSimulator& simulator = creature.alife();
    CSE_ALifeDynamicObject* const hand = cause == Person || cause == Beast || cause == Player || cause == Script ?
        std::as_const(simulator).objects().object(killer, true) :
        nullptr;
    // Whom nobody killed names himself, as online.
    CSE_ALifeDynamicObject* const by = hand ? hand : &creature;
    const u16 id = creature.ID, by_id = by->ID;

    creature.set_killer_id(by_id);
    creature.on_death(by); // the class of the scripts takes him out of his squad and tells of it
    if (std::as_const(simulator).objects().object(id, true) != &creature)
        return true; // a script has let the object go

    if (auto* const member = smart_cast<CSE_ALifeMonsterAbstract*>(&creature); member && member->m_group_id != 0xffff)
        std::as_const(simulator).groups().object(member->m_group_id).notify_on_member_death(member);
    simulator.scheduled().remove(&creature, true);

    static CScriptFunction<void> fallen("dead_air_x64_life_bodies.fallen");
    if (fallen.find())
        fallen(u32(id), u32(by_id), bool(leaves_body));

    if (leaves_body)
        lay_apart(creature, simulator);
    else
        simulator.release(&creature, true);
    return true;
}

bool Remembered(CSE_ALifeCreatureAbstract& creature, const life::State& state)
{
    if (!creature.m_game_death_time)
        return false;
    const life::Time moment = LifeView::MomentOf(creature.m_game_death_time);
    return std::ranges::any_of(state.journal, [&](const life::Entry& entry)
        { return speaks_of_death(entry) && speaks_of(entry, creature.m_tGraphID, moment); });
}

bool ClearBodies(const life::Rules& rules, const life::State& state)
{
    CALifeSimulator* const simulator = const_cast<CALifeSimulator*>(ai().get_alife());
    const std::shared_ptr<const life::Map>& map = LifeView::Now().map;
    Look& look = s_look;
    if (!simulator || !map)
        return false;
    if (!look.on || look.seed != state.seed || look.origin != state.origin)
    {
        look = {};
        look.seed = state.seed;
        look.origin = state.origin;
        look.on = true;
    }

    if (look.chosen)
        let_go(look, *simulator);
    else if (find_bodies(look, *simulator, *map))
    {
        choose(look, rules.limit, state);
        look.chosen = true;
    }
    look.on = !look.chosen || !look.bodies.empty();
    return look.on;
}
} // namespace LifeDeath
