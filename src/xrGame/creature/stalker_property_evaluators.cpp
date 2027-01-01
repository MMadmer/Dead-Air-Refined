////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_property_evaluators.cpp
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker property evaluators classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_property_evaluators.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/stalker_decision_space.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "creature/ai/ai_monsters_misc.h"
#include "item/Inventory.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "item/item_manager.h"
#include "creature/enemy_manager.h"
#include "base/ai_space.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_human_brain.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/agent_manager.h"
#include "creature/agent_enemy_manager.h"
#include "creature/agent_member_manager.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/stalker_animation_manager.h"
#include "item/Weapon.h"
#include "creature/da_ai_knowledge.h"
#include "alife/alife_simulator_base.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "item/HudItem.h"
#include "item/InventoryOwner.h"
#include "base/memory_space.h"
#include "creature/object_handler.h"
#include "base/object_manager.h"
#include "base/property_storage.h"
#include "creature/smart_cover.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "level/vision_client.h"
#include "xrEngine/ObjectRef.h"
#include "alife/alife_monster_brain.h"
#include "base/alife_space.h"
#include "creature/stalker_data.h"

using namespace StalkerDecisionSpace;

using _value_type = CStalkerPropertyEvaluator::_value_type;

namespace
{
// configs\engine\stalker_combat.ltx
struct CourageData
{
    u32 decided_for; // ms
    float group_within, in_the_way;

    void Read(const Tuning::Section& in)
    {
        in(decided_for, "decided_for");
        in(group_within, "group_within");
        in(in_the_way, "in_the_way");
    }
};
const Tuning::Table<CourageData> g_courage{"engine_stalker_courage"};

// configs\engine\stalker_grenade.ltx
struct ThrowFromData
{
    float enemy_from;

    void Read(const Tuning::Section& in) { in(enemy_from, "enemy_from"); }
};
const Tuning::Table<ThrowFromData> g_throw_from{"engine_stalker_throw"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorALife
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorALife::CStalkerPropertyEvaluatorALife(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorALife::evaluate() { return (!!ai().get_alife()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorAlive
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorAlive::CStalkerPropertyEvaluatorAlive(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorAlive::evaluate() { return (!!object().g_Alive()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorItems
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorItems::CStalkerPropertyEvaluatorItems(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorItems::evaluate() { return (!!m_object->memory().item().selected()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemies
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorEnemies::CStalkerPropertyEvaluatorEnemies(
    CAI_Stalker* object, LPCSTR evaluator_name, u32 time_to_wait, const bool* dont_wait)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
    m_time_to_wait = time_to_wait;
    m_dont_wait = dont_wait;
}

_value_type CStalkerPropertyEvaluatorEnemies::evaluate()
{
    if (m_object->memory().enemy().selected())
        return (true);

    if (m_dont_wait && *m_dont_wait)
        return (false);

    if (Device.dwTimeGlobal < m_object->memory().enemy().last_enemy_time() + m_time_to_wait)
        return (true);

    return (false);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorSeeEnemy
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorSeeEnemy::CStalkerPropertyEvaluatorSeeEnemy(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorSeeEnemy::evaluate()
{
    return (m_object->memory().enemy().selected() ?
            m_object->memory().visual().visible_now(m_object->memory().enemy().selected()) :
            false);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemySeeMe
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorEnemySeeMe::CStalkerPropertyEvaluatorEnemySeeMe(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorEnemySeeMe::evaluate()
{
    const CEntityAlive* enemy = m_object->memory().enemy().selected();
    if (!enemy)
        return (false);

    const CCustomMonster* enemy_monster = smart_cast<const CCustomMonster*>(enemy);
    if (enemy_monster)
        return (enemy_monster->memory().visual().visible_now(m_object));

    const CActor* actor = smart_cast<const CActor*>(enemy);
    if (actor)
        return (actor->memory().visual().visible_now(m_object));

    return (false);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorItemToKill
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorItemToKill::CStalkerPropertyEvaluatorItemToKill(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorItemToKill::evaluate() { return (!!m_object->item_to_kill()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorItemCanKill
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorItemCanKill::CStalkerPropertyEvaluatorItemCanKill(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorItemCanKill::evaluate() { return (m_object->item_can_kill()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorFoundItemToKill
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorFoundItemToKill::CStalkerPropertyEvaluatorFoundItemToKill(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorFoundItemToKill::evaluate() { return (m_object->remember_item_to_kill()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorFoundAmmo
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorFoundAmmo::CStalkerPropertyEvaluatorFoundAmmo(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorFoundAmmo::evaluate() { return (m_object->remember_ammo()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorReadyToKillSmartCover
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorReadyToKillSmartCover::CStalkerPropertyEvaluatorReadyToKillSmartCover(
    CAI_Stalker* object, LPCSTR evaluator_name, u32 min_ammo_count)
    : inherited(object, evaluator_name, min_ammo_count)
{
}

_value_type CStalkerPropertyEvaluatorReadyToKillSmartCover::evaluate()
{
    if (m_object->movement().current_params().cover() && !m_object->movement().current_params().cover()->can_fire())
        return (true);

    return (inherited::evaluate());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorReadyToKill
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorReadyToKill::CStalkerPropertyEvaluatorReadyToKill(
    CAI_Stalker* object, LPCSTR evaluator_name, u32 min_ammo_count)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name), m_min_ammo_count(min_ammo_count)
{
}

_value_type CStalkerPropertyEvaluatorReadyToKill::evaluate()
{
    if (!m_object->ready_to_kill() || !m_object->best_weapon())
        return (false);

    if (!m_min_ammo_count)
        return (true);

    CWeapon& best_weapon = smart_cast<CWeapon&>(*m_object->best_weapon());
    if (best_weapon.GetAmmoElapsed() <= (int)m_min_ammo_count)
    {
        if (best_weapon.GetAmmoMagSize() <= (int)m_min_ammo_count)
            return (best_weapon.GetState() != CWeapon::eReload);
        else
            return (false);
    }

    return (best_weapon.GetState() != CWeapon::eReload);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorReadyToDetour
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorReadyToDetour::CStalkerPropertyEvaluatorReadyToDetour(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorReadyToDetour::evaluate() { return (m_object->ready_to_detour()); }
//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorAnomaly
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorAnomaly::CStalkerPropertyEvaluatorAnomaly(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorAnomaly::evaluate()
{
    if (!m_object->undetected_anomaly())
        return (false);

    if (!m_object->memory().enemy().selected())
        return (true);

    u32 result = dwfChooseAction(g_courage->decided_for, m_object->panic_threshold(), 0.f, 0.f, 0.f, m_object->g_Team(),
        m_object->g_Squad(), m_object->g_Group(), 0, 1, 2, 3, 4, m_object, g_courage->group_within);
    return (!result);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorInsideAnomaly
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorInsideAnomaly::CStalkerPropertyEvaluatorInsideAnomaly(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorInsideAnomaly::evaluate()
{
    if (!m_object->inside_anomaly())
        return (false);

    if (!m_object->memory().enemy().selected())
        return (true);

    u32 result = dwfChooseAction(g_courage->decided_for, m_object->panic_threshold(), 0.f, 0.f, 0.f, m_object->g_Team(),
        m_object->g_Squad(), m_object->g_Group(), 0, 1, 2, 3, 4, m_object, g_courage->group_within);
    return (!result);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorPanic
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorPanic::CStalkerPropertyEvaluatorPanic(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorPanic::evaluate()
{
    if (object().animation().global_selector())
        return (false);

    u32 result = dwfChooseAction(g_courage->decided_for, m_object->panic_threshold(), 0.f, 0.f, 0.f, m_object->g_Team(),
        m_object->g_Squad(), m_object->g_Group(), 0, 1, 2, 3, 4, m_object, g_courage->group_within);
    return (!!result);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorSmartTerrainTask
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorSmartTerrainTask::CStalkerPropertyEvaluatorSmartTerrainTask(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorSmartTerrainTask::evaluate()
{
    if (!ai().get_alife())
        return (false);

    CSE_ALifeHumanAbstract* stalker =
        smart_cast<CSE_ALifeHumanAbstract*>(ai().alife().objects().object(m_object->ID(), true));
    if (!stalker)
        return (false);

    VERIFY(stalker);
    stalker->brain().select_task();
    return (stalker->m_smart_terrain_id != 0xffff);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemyReached
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorEnemyReached::CStalkerPropertyEvaluatorEnemyReached(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorEnemyReached::evaluate()
{
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    ALife::_OBJECT_ID processor_id = object().agent_manager().enemy().wounded_processor(enemy);
    if (processor_id != object().ID())
        return (false);

    // Reached by the known position (W3): exact while seen, else the belief; unknown = not reached.
    const float distance = DaAi::Know::known_distance(object(), *enemy);
    return distance >= 0.f && distance <= g_stalker_combat->wounded_reached;
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorPlayerOnThePath
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorPlayerOnThePath::CStalkerPropertyEvaluatorPlayerOnThePath(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorPlayerOnThePath::evaluate()
{
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    if (!object().is_relation_enemy(Actor()))
        return (false);

    if (!m_object->memory().visual().visible_now(Actor()))
        return (false);

    return (object().movement().is_object_on_the_way(Actor(), g_courage->in_the_way));
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemyCriticallyWounded
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorEnemyCriticallyWounded::CStalkerPropertyEvaluatorEnemyCriticallyWounded(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorEnemyCriticallyWounded::evaluate()
{
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    const CAI_Stalker* enemy_stalker = smart_cast<const CAI_Stalker*>(enemy);
    if (!enemy_stalker)
        return (false);

    return (const_cast<CAI_Stalker*>(enemy_stalker)->critically_wounded());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorShouldThrowGrenade
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorShouldThrowGrenade::CStalkerPropertyEvaluatorShouldThrowGrenade(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorShouldThrowGrenade::evaluate()
{

    if (m_storage->property(eWorldPropertyStartedToThrowGrenade))
        return (true);

    if (!m_storage->property(eWorldPropertyInCover) && !m_storage->property(eWorldPropertyPositionHolded) &&
        !m_storage->property(eWorldPropertyEnemyDetoured))
        return (false);

    // do not throw grenades too often
    if (object().last_throw_time() + object().throw_time_interval() >= Device.dwTimeGlobal)
        return (false);

    // throw grenades only in case when we have them
    if (!object().inventory().GrenadeInSlot())
        return (false);

    // do not throw grenades when there is no enemies
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    if (!enemy->human_being())
        return (false);

    if (object().memory().visual().visible_now(enemy))
        return (false);

    // do not throw grenades when object is not in our memory (how this can be?)
    CMemoryInfo mem_object = object().memory().memory(enemy);
    if (!mem_object.m_object)
        return (false);

    Fvector const& position = mem_object.m_object_params.m_position;
    u32 const& enemy_vertex_id = mem_object.m_object_params.m_level_vertex_id;
    if (object().Position().distance_to_sqr(position) < _sqr(g_throw_from->enemy_from))
        return (false);

    if (!object().agent_manager().member().can_throw_grenade(position))
        return (false);

    // setup throw target
    object().throw_target(position, enemy_vertex_id, const_cast<CEntityAlive*>(enemy));

    // here we should check if we are unable to stop grenade throwing
    // in this case we should return true
    if (object().inventory().GrenadeInSlot() == object().inventory().ActiveItem())
        return (true);

    // do not throw grenades when throw trajectory is obstructed
    if (!object().throw_enabled())
        return (false);

    // do throw grenade
    return (true);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorTooFarToKillEnemy
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorTooFarToKillEnemy::CStalkerPropertyEvaluatorTooFarToKillEnemy(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorTooFarToKillEnemy::evaluate()
{
    if (!object().memory().enemy().selected())
        return (false);

    if (!object().best_weapon())
        return (false);

    CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());
    return (object().too_far_to_kill_enemy(mem_object.m_object_params.m_position));
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorLowCover
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorLowCover::CStalkerPropertyEvaluatorLowCover(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : nullptr, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorLowCover::evaluate()
{
    return (false);

}
