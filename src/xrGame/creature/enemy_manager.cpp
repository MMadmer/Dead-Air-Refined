////////////////////////////////////////////////////////////////////////////
//	Module 		: enemy_manager.cpp
//	Created 	: 30.12.2003
//  Modified 	: 30.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Enemy manager
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/hit_memory_manager.h"
#include "alife/ef_storage.h"
#include "alife/ef_pattern.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/script_game_object.h"
#include "base/ai_space.h"
#include "player/Actor.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/movement_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_enemy_manager.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_npc.h"
#include "alife/ai_trace.h"
#include "creature/CustomMonster.h"
#include "alife/ef_base.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/memory_space.h"
#include "xrCore/Tuning.h"

namespace
{
struct EnemyChoice
{
    float unhurt, hit_by_player, hit_by_other, seen, distance, odds;
    u32 keeps_player, keeps_after_player, keeps_other;
    u32 quiet, anger;

    void Read(const Tuning::Section& in)
    {
        in(unhurt, "unhurt");
        in(hit_by_player, "hit_by_player");
        in(hit_by_other, "hit_by_other");
        in(seen, "seen");
        in(distance, "distance", EPS_L);
        in(odds, "odds", EPS_L);
        in(keeps_player, "keeps_player");
        in(keeps_after_player, "keeps_after_player");
        in(keeps_other, "keeps_other");
        in(quiet, "quiet");
        in(anger, "anger");
    }
};
const Tuning::Table<EnemyChoice> g_enemy_choice{"engine_enemy_choice"};

// Distance to a candidate as the observer knows it: a stalker measures to its belief, not to the object (W3); an
// unknown one counts as far away.
float known_distance(const CCustomMonster& observer, const CAI_Stalker* stalker, const CEntityAlive& object)
{
    if (!stalker || !DaAi::Know::active(*stalker))
        return observer.Position().distance_to(object.Position());
    const float distance = DaAi::Know::known_distance(*stalker, object);
    return distance < 0.f ? flt_max : distance;
}

float known_distance_sqr(const CCustomMonster& observer, const CAI_Stalker* stalker, const CEntityAlive& object)
{
    if (!stalker || !DaAi::Know::active(*stalker))
        return observer.Position().distance_to_sqr(object.Position());
    const float distance = DaAi::Know::known_distance(*stalker, object);
    return distance < 0.f ? flt_max : _sqr(distance);
}
} // namespace

namespace HeldFire
{
namespace
{
constexpr u16 nobody = u16(-1);

struct Pair
{
    u16 side, other;
    u32 until;

    [[nodiscard]] bool of(const u16 a, const u16 b) const
    {
        return (side == a && (other == b || other == anybody)) || (side == b && (other == a || other == anybody));
    }
};
xr_vector<Pair> s_held, s_angry, s_fights;

[[nodiscard]] bool stands(const xr_vector<Pair>& pairs, const u16 a, const u16 b)
{
    return std::ranges::any_of(pairs, [&](const Pair& pair) { return pair.of(a, b) && Device.dwTimeGlobal < pair.until; });
}

void drop(xr_vector<Pair>& pairs, const u16 a, const u16 b)
{
    std::erase_if(pairs, [&](const Pair& pair) { return pair.of(a, b) || Device.dwTimeGlobal >= pair.until; });
}

void put(xr_vector<Pair>& pairs, const u16 a, const u16 b, const u32 milliseconds)
{
    drop(pairs, a, b);
    pairs.push_back({a, b, Device.dwTimeGlobal + milliseconds});
}

[[nodiscard]] u16 side_of(const CEntityAlive& creature)
{
    if (smart_cast<const CActor*>(&creature))
        return player;
    if (const CAI_Stalker* const stalker = smart_cast<const CAI_Stalker*>(&creature); stalker && stalker->da_ai())
        return stalker->da_ai()->squad_id;
    const CALifeSimulator* const alife = ai().get_alife();
    const auto* const monster =
        alife ? smart_cast<const CSE_ALifeMonsterAbstract*>(alife->objects().object(creature.ID(), true)) : nullptr;
    return monster ? monster->m_group_id : nobody;
}

[[nodiscard]] bool truce(const u16 a, const u16 b) { return LifeView::Truce(a, b) && !stands(s_angry, a, b); }
} // namespace

bool between(const CEntityAlive& one, const CEntityAlive& other)
{
    const LifeView::World& world = LifeView::Now();
    if (s_held.empty() && (!world || world.state->truces.empty()))
        return false;
    const u16 a = side_of(one), b = side_of(other);
    return stands(s_held, a, b) || truce(a, b);
}

bool hold(const u16 side, const u16 other, const u32 milliseconds)
{
    if (stands(s_angry, side, other))
        return false;
    put(s_held, side, other, milliseconds);
    return true;
}

bool held(const u16 side, const u16 other) { return stands(s_held, side, other); }

void let_go(const u16 side, const u16 other)
{
    std::erase_if(s_held, [&](const Pair& pair)
        { return pair.of(side, other) || (other == anybody && (pair.side == side || pair.other == side)); });
}

void renew(const u16 side, const u16 other) { drop(s_angry, side, other); }

void forget()
{
    s_held.clear();
    s_angry.clear();
    s_fights.clear();
}

void struck(const CEntityAlive& victim, const CEntityAlive& by)
{
    const u16 a = side_of(by), b = side_of(victim);
    if (a == nobody || b == nobody || a == b)
        return;
    const bool ended = truce(a, b), goes_on = stands(s_fights, a, b);
    drop(s_held, a, b);
    put(s_angry, a, b, g_enemy_choice->anger);
    // The life asks of companies alone: what the player does comes to it as deaths and as what was seen.
    if (a == player || b == player || !LifeView::Squad(a) || !LifeView::Squad(b))
        return;
    put(s_fights, a, b, g_enemy_choice->quiet);
    if (ended || !goes_on)
        LifeFacts::Tell(life::fact::Shot{a, b});
}
} // namespace HeldFire

CEnemyManager::CEnemyManager(CCustomMonster* object)
{
    VERIFY(object);
    m_object = object;
    m_ignore_monster_threshold = 1.f;
    m_max_ignore_distance = 0.f;
    m_last_enemy_time = 0;
    m_last_enemy_change = 0;
    m_stalker = smart_cast<CAI_Stalker*>(object);
    m_enable_enemy_change = true;
    m_smart_cover_enemy = nullptr;
}

bool CEnemyManager::is_useful(const CEntityAlive* entity_alive) const { return (m_object->useful(this, entity_alive)); }
bool CEnemyManager::useful(const CEntityAlive* entity_alive) const
{
    if (!entity_alive->g_Alive())
        return (false);

    if ((entity_alive->spatial.type & STYPE_VISIBLEFORAI) != STYPE_VISIBLEFORAI)
        return (false);

    if ((m_object->ID() == entity_alive->ID()) || !m_object->is_relation_enemy(entity_alive))
        return (false);

    if (!ai().get_level_graph() || !ai().level_graph().valid_vertex_id(entity_alive->ai_location().level_vertex_id()))
        return (false);

    if (m_object->human_being() && !entity_alive->human_being() && !expedient(entity_alive) &&
        (evaluate(entity_alive) >= m_ignore_monster_threshold) &&
        (known_distance(*m_object, m_stalker, *entity_alive) >= m_max_ignore_distance))
        return (false);

    if (HeldFire::between(*m_object, *entity_alive))
        return (false);

    if (!m_useful_callback)
        return (true);
    // A stalker reuses the script's recent answer about this target: the callback is a Lua call per candidate and
    // memory update, and the checks above still run every time.
    if (bool cached{}; m_stalker && DaAi::Know::cached_enemy_callback(*m_stalker, entity_alive->ID(), cached))
        return (cached);
    const bool result = m_useful_callback(m_object->lua_game_object(), entity_alive->lua_game_object());
    if (m_stalker)
        DaAi::Know::store_enemy_callback(*m_stalker, entity_alive->ID(), result);
    return (result);
}

float CEnemyManager::do_evaluate(const CEntityAlive* object) const { return (m_object->evaluate(this, object)); }
float CEnemyManager::evaluate(const CEntityAlive* object) const
{
    //	Msg						("[%6d] enemy manager %s evaluates
    //%s",Device.dwTimeGlobal,*m_object->cName(),*object->cName());

    bool actor = (!!smart_cast<CActor const*>(object));
    const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(object);
    bool wounded = stalker ? stalker->wounded(&m_object->movement().restrictions()) : false;
    if (wounded)
    {
        if (m_stalker && m_stalker->agent_manager().enemy().assigned_wounded(object, m_stalker))
            return (0.f);

        return (known_distance_sqr(*m_object, m_stalker, *object));
    }

    float penalty = g_enemy_choice->unhurt;

    // if we are hit
    if (object == m_object->memory().hit().last_hit_object())
    {
        if (actor)
            penalty -= g_enemy_choice->hit_by_player;
        else
            penalty -= g_enemy_choice->hit_by_other;
    }

    // if we see object
    if (m_object->memory().visual().visible_now(object))
        penalty -= g_enemy_choice->seen;

    ai().ef_storage().non_alife().member_item() = nullptr;
    ai().ef_storage().non_alife().enemy_item() = nullptr;
    ai().ef_storage().non_alife().member() = m_object;
    ai().ef_storage().non_alife().enemy() = object;

    float distance = known_distance_sqr(*m_object, m_stalker, *object);
    // The odds read the enemy's weapon and health: a stalker judges only an enemy in its own sight, others are even.
    CPatternFunction& odds = *ai().ef_storage().m_pfVictoryProbability;
    const float victory = !m_stalker || !DaAi::Know::active(*m_stalker) || DaAi::Know::sees_now(*m_stalker, object) ?
        odds.ffGetValue() :
        (odds.ffGetMinResultValue() + odds.ffGetMaxResultValue()) / 2.f;
    return (penalty + distance / g_enemy_choice->distance + victory / g_enemy_choice->odds);
}

bool CEnemyManager::expedient(const CEntityAlive* object) const
{
    ai().ef_storage().non_alife().member() = m_object;
    VERIFY(ai().ef_storage().non_alife().member());
    ai().ef_storage().non_alife().enemy() = object;

    if (ai().ef_storage().m_pfExpediency->dwfGetDiscreteValue())
        return (true);

    // A stalker counts only a hit it took itself; the shared pool entry also carries its mates' hits.
    if (const CHitObject* hit = m_object->memory().hit().hit(ai().ef_storage().non_alife().enemy()))
    {
        return !m_stalker || !DaAi::Know::active(*m_stalker) ||
            hit->m_squad_mask.test(m_stalker->memory().visual().mask());
    }
    return (false);
}

void CEnemyManager::reload(LPCSTR section)
{
    m_ignore_monster_threshold = READ_IF_EXISTS(pSettings, r_float, section, "ignore_monster_threshold", 1.f);
    m_max_ignore_distance = READ_IF_EXISTS(pSettings, r_float, section, "max_ignore_distance", 0.f);
    m_last_enemy_time = 0;
    m_last_enemy = nullptr;
    m_last_enemy_change = 0;
    m_useful_callback.clear();
}

void CEnemyManager::ignore_monster_threshold(const float& ignore_monster_threshold)
{
    m_ignore_monster_threshold = ignore_monster_threshold;
}

void CEnemyManager::restore_ignore_monster_threshold()
{
    m_ignore_monster_threshold =
        READ_IF_EXISTS(pSettings, r_float, m_object->cNameSect().c_str(), "ignore_monster_threshold", 1.f);
}

float CEnemyManager::ignore_monster_threshold() const { return (m_ignore_monster_threshold); }
void CEnemyManager::max_ignore_monster_distance(const float& max_ignore_monster_distance)
{
    m_max_ignore_distance = max_ignore_monster_distance;
}

void CEnemyManager::restore_max_ignore_monster_distance()
{
    m_max_ignore_distance = READ_IF_EXISTS(pSettings, r_float, m_object->cNameSect().c_str(), "max_ignore_distance", 0.f);
}

float CEnemyManager::max_ignore_monster_distance() const { return (m_max_ignore_distance); }
bool CEnemyManager::change_from_wounded(const CEntityAlive* current, const CEntityAlive* previous) const
{
    const CAI_Stalker* current_stalker = smart_cast<const CAI_Stalker*>(current);
    if (!current_stalker)
        return (false);

    if (current_stalker->wounded())
        return (false);

    const CAI_Stalker* previous_stalker = smart_cast<const CAI_Stalker*>(previous);
    if (!previous_stalker)
        return (false);

    if (!previous_stalker->wounded())
        return (false);

    return (true);
}

IC bool CEnemyManager::enemy_inertia(const CEntityAlive* previous_enemy) const
{
    if (smart_cast<CActor const*>(m_selected.get()))
        return (Device.dwTimeGlobal <= (m_last_enemy_change + g_enemy_choice->keeps_player));

    if (previous_enemy && smart_cast<CActor const*>(previous_enemy))
        return (Device.dwTimeGlobal <= (m_last_enemy_change + g_enemy_choice->keeps_after_player));

    return (Device.dwTimeGlobal <= (m_last_enemy_change + g_enemy_choice->keeps_other));
}

void CEnemyManager::on_enemy_change(const CEntityAlive* previous_enemy)
{
    VERIFY(previous_enemy);
    VERIFY(selected());

    if (!previous_enemy->g_Alive())
    {
        m_last_enemy_change = Device.dwTimeGlobal;
        return;
    }

    if (change_from_wounded(selected(), previous_enemy))
    {
        m_last_enemy_change = Device.dwTimeGlobal;
        return;
    }

    if (enemy_inertia(previous_enemy))
    {
        m_selected = previous_enemy;
        return;
    }

    if (!m_object->memory().visual().visible_now(previous_enemy) && m_object->memory().visual().visible_now(selected()))
    {
        m_last_enemy_change = Device.dwTimeGlobal;
        return;
    }

    m_last_enemy_change = Device.dwTimeGlobal;
}

void CEnemyManager::remove_wounded()
{
    struct no_wounded
    {
        IC static bool predicate(const CEntityAlive* enemy)
        {
            const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(enemy);
            if (!stalker)
                return (false);

            if (!stalker->wounded())
                return (false);

            return (true);
        }
    };

    m_objects.erase(std::remove_if(m_objects.begin(), m_objects.end(), &no_wounded::predicate), m_objects.end());
}

void CEnemyManager::process_wounded(bool& only_wounded)
{
    only_wounded = true;
    ENEMIES::const_iterator I = m_objects.begin();
    ENEMIES::const_iterator E = m_objects.end();
    for (; I != E; ++I)
    {
        const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(I->get());
        if (stalker && stalker->wounded())
            continue;

        only_wounded = false;
        break;
    }

    if (only_wounded)
    {
        return;
    }

    remove_wounded();
}

bool CEnemyManager::need_update(const bool& only_wounded) const
{
    if (!selected())
        return (true);

    if (!selected()->g_Alive())
        return (true);

    if (!m_object->is_relation_enemy(selected()) || HeldFire::between(*m_object, *selected()))
        return (true);

    if (enable_enemy_change() && !m_object->memory().visual().visible_now(selected()))
        return (true);

    if (only_wounded)
        return (false);

    const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(selected());
    if (stalker && stalker->wounded())
        return (true);

    u32 last_hit_time = m_object->memory().hit().last_hit_time();
    if (last_hit_time && (last_hit_time > m_last_enemy_change))
    {
        CEntityAlive const* alive_enemy =
            smart_cast<CEntityAlive const*>(m_object->memory().hit().last_hit_object());
        if (alive_enemy && m_object->is_relation_enemy(alive_enemy))
            return (true);
    }

    return (false);
}

void CEnemyManager::try_change_enemy()
{
    const CEntityAlive* previous_selected = selected();

    bool only_wounded;
    process_wounded(only_wounded);
    if (!need_update(only_wounded))
        return;

    inherited::update();

    if (selected() != previous_selected)
    {
        if (selected() && previous_selected)
            on_enemy_change(previous_selected);
        else
            m_last_enemy_change = Device.dwTimeGlobal;
    }

    if (selected() != previous_selected)
    {
        AiTrace::put(AiTrace::Event::Enemy, m_object->ID(), selected() ? selected()->ID() : AiTrace::none,
            previous_selected ? previous_selected->ID() : AiTrace::none);
        m_object->on_enemy_change(previous_selected);
    }
}

void CEnemyManager::update()
{
    try_change_enemy();

    if (selected())
    {
        m_last_enemy_time = Device.dwTimeGlobal;
        m_last_enemy = selected();
    }
}
