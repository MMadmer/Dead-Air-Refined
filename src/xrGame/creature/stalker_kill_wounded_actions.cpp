////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_kill_wounded_actions.cpp
//	Created 	: 25.05.2006
//  Modified 	: 25.05.2006
//	Author		: Dmitriy Iassenev
//	Description : Stalker kill wounded action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_kill_wounded_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "item/Inventory.h"
#include "item/WeaponMagazined.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/sight_manager.h"
#include "base/memory_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/visual_memory_manager.h"
#include "object/GameObject.h"
#include "creature/sound_player.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "base/stalker_decision_space.h"
#include "creature/agent_manager.h"
#include "creature/agent_enemy_manager.h"
#include "creature/da_ai_knowledge.h"
#include "creature/action_base.h"
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "base/Hit.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/property_storage.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "item/Weapon.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"
#include "creature/stalker_data.h"

namespace
{
// configs\engine\stalker_combat.ltx
struct FinishData
{
    Ivector2 rounds, pause; // of bursts, and ms between them
    float stops_at;
    u32 tries_for; // ms

    void Read(const Tuning::Section& in)
    {
        in(rounds, "rounds", 0, type_max<s32>);
        in(pause, "pause", 0, type_max<s32>);
        in(stops_at, "stops_at");
        in(tries_for, "tries_for");
    }
};
const Tuning::Table<FinishData> g_finish{"engine_stalker_finish"};
} // namespace

using namespace StalkerSpace;
using namespace StalkerDecisionSpace;

CInventoryItem* weapon_to_kill(const CAI_Stalker* object)
{
    if (!object->inventory().ItemFromSlot(INV_SLOT_2))
        return (object->best_weapon());

    CWeaponMagazined* temp = smart_cast<CWeaponMagazined*>(object->inventory().ItemFromSlot(INV_SLOT_2));
    if (!temp)
        return (object->best_weapon());

    if (!temp->can_kill())
        return (object->best_weapon());

    return (temp);
}

bool should_process(CAI_Stalker& object, const CEntityAlive* enemy)
{
    if (object.agent_manager().enemy().wounded_processed(enemy))
        return (false);

    ALife::_OBJECT_ID processor_id = object.agent_manager().enemy().wounded_processor(enemy);
    if ((processor_id != ALife::_OBJECT_ID(-1)) && (processor_id != object.ID()))
        return (false);

    return (true);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionReachWounded
//////////////////////////////////////////////////////////////////////////

CStalkerActionReachWounded::CStalkerActionReachWounded(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionReachWounded::initialize()
{
    inherited::initialize();

    m_storage->set_property(eWorldPropertyWoundedEnemyPrepared, false);
    m_storage->set_property(eWorldPropertyWoundedEnemyAimed, false);
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_mental_state(eMentalStateFree);
    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));
    object().movement().set_movement_type(eMovementTypeWalk);
    object().set_goal(eObjectActionIdle, weapon_to_kill(&object()), u32(g_finish->rounds.x),
        u32(g_finish->rounds.y), u32(g_finish->pause.x), u32(g_finish->pause.y));
}

void CStalkerActionReachWounded::finalize()
{
    inherited::finalize();
}

void CStalkerActionReachWounded::execute()
{
    inherited::execute();

    if (!object().memory().enemy().selected())
        return;

    const CEntityAlive* enemy = object().memory().enemy().selected();

    if (object().agent_manager().enemy().wounded_processed(enemy))
    {
        object().movement().set_movement_type(eMovementTypeStand);
        return;
    }

    CMemoryInfo mem_object = object().memory().memory(enemy);

    if (!mem_object.m_object)
    {
        object().movement().set_movement_type(eMovementTypeStand);
        return;
    }

    if (object().movement().accessible(mem_object.m_object_params.m_level_vertex_id))
        object().movement().set_level_dest_vertex(mem_object.m_object_params.m_level_vertex_id);
    else
        object().movement().set_nearest_accessible_position(
            ai().level_graph().vertex_position(mem_object.m_object_params.m_level_vertex_id),
            mem_object.m_object_params.m_level_vertex_id);

    if (should_process(object(), enemy))
    {
        object().movement().set_movement_type(eMovementTypeWalk);
        return;
    }

    ALife::_OBJECT_ID processor_id = object().agent_manager().enemy().wounded_processor(enemy);
    if (processor_id == ALife::_OBJECT_ID(-1))
    {
        object().movement().set_movement_type(eMovementTypeStand);
        return;
    }

    if (object().Position().distance_to_sqr(mem_object.m_object_params.m_position) < _sqr(g_finish->stops_at))
    {
        object().movement().set_movement_type(eMovementTypeStand);
        return;
    }

    object().movement().set_movement_type(eMovementTypeWalk);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionAimWounded
//////////////////////////////////////////////////////////////////////////

CStalkerActionAimWounded::CStalkerActionAimWounded(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionAimWounded::initialize()
{
    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);
    object().CObjectHandler::set_goal(
        eObjectActionAimReady1, weapon_to_kill(&object()), u32(g_finish->rounds.x),
        u32(g_finish->rounds.y), u32(g_finish->pause.x), u32(g_finish->pause.y));

    const CEntityAlive* enemy = object().memory().enemy().selected();
    object().sight().setup(CSightAction(enemy, true));
    object().agent_manager().enemy().wounded_processed(enemy, true);

    if (!object().memory().visual().visible_now(enemy))
        object().movement().set_movement_type(eMovementTypeWalk);

}

void CStalkerActionAimWounded::execute()
{
    inherited::execute();

    if (first_time())
        return;

    if (!completed())
        return;

    if (!should_process(object(), object().memory().enemy().selected()))
        return;

    const SBoneRotation& head = object().movement().m_head;
    if (!fsimilar(head.current.yaw, head.target.yaw))
        return;

    if (!fsimilar(head.current.pitch, head.target.pitch))
        return;

    if (!object().memory().visual().visible_now(object().memory().enemy().selected()))
        return;

    m_storage->set_property(eWorldPropertyWoundedEnemyAimed, true);
}

void CStalkerActionAimWounded::finalize()
{
    inherited::finalize();

}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionPrepareWounded
//////////////////////////////////////////////////////////////////////////

CStalkerActionPrepareWounded::CStalkerActionPrepareWounded(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionPrepareWounded::initialize()
{
    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);
    object().sound().play(eStalkerSoundKillWounded);
    object().CObjectHandler::set_goal(
        eObjectActionAimReady1, weapon_to_kill(&object()), u32(g_finish->rounds.x),
        u32(g_finish->rounds.y), u32(g_finish->pause.x), u32(g_finish->pause.y));
}

void CStalkerActionPrepareWounded::finalize()
{
    inherited::finalize();

    object().sound().set_sound_mask(0);
}

void CStalkerActionPrepareWounded::execute()
{
    inherited::execute();

    if (!object().memory().enemy().selected())
        return;

    if (!should_process(object(), object().memory().enemy().selected()))
    {
        object().sound().set_sound_mask((u32)eStalkerSoundMaskKillWounded);
        return;
    }

    const CEntityAlive* enemy = object().memory().enemy().selected();

    if (object().agent_manager().enemy().wounded_processor(enemy) != object().ID())
        return;

    //	not a bug since killer do not look at enemy and can be too close
    //	to see him straight forward
    //	VERIFY						(object().memory().visual().visible_now(enemy));
    object().sight().setup(CSightAction(enemy, true, true));

    if (!object().sound().active_sound_count(true))
        m_storage->set_property(eWorldPropertyWoundedEnemyPrepared, true);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillWounded
//////////////////////////////////////////////////////////////////////////

CStalkerActionKillWounded::CStalkerActionKillWounded(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionKillWounded::initialize()
{
    inherited::initialize();

    m_storage->set_property(eWorldPropertyPausedAfterKill, true);
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);
    m_started = Device.dwTimeGlobal;
    m_weapon = u16(-1);
    m_fired = false;
}

bool CStalkerActionKillWounded::blow_is_due()
{
    const CInventoryItem* const item = object().inventory().ActiveItem();
    const auto* const weapon = smart_cast<const CWeapon*>(item);
    if (!weapon)
        return true;
    if (const u16 id = item->object().ID(); id != m_weapon)
        m_weapon = id;
    else if (weapon->GetAmmoElapsed() < m_rounds)
        m_fired = true;
    m_rounds = weapon->GetAmmoElapsed();

    return m_fired || Device.dwTimeGlobal >= m_started + g_finish->tries_for;
}

void CStalkerActionKillWounded::finalize() { inherited::finalize(); }
void CStalkerActionKillWounded::execute()
{
    inherited::execute();

    if (!object().memory().enemy().selected())
        return;

    const CEntityAlive* enemy = object().memory().enemy().selected();
    object().sight().setup(CSightAction(enemy, true, true));
    object().sight().face();
    object().set_goal(eObjectActionFire1, weapon_to_kill(&object()), u32(g_finish->rounds.x),
        u32(g_finish->rounds.y), u32(g_finish->pause.x), u32(g_finish->pause.y));

    if (!object().inventory().ActiveItem())
        return;

    const bool due = blow_is_due();

    if (!due ||
        (object().memory().visual().visible_now(enemy) && object().can_kill_enemy() && !object().can_kill_member()))
        return;

    // The finishing hit below goes through anything: only for a victim within reach of what the NPC saw lately.
    if (!DaAi::Know::may_finish_unseen(object(), *enemy, g_stalker_combat->wounded_reached))
        return;

    // this is fake
    // but sometimes enemy can not be visible
    // when it plays animation inside another object
    // therefore we should use this ugly workaround
    // and hit enemy virtually
    SHit HS;
    HS.whoID = object().ID();
    HS.weaponID = weapon_to_kill(&object())->object().ID();
    HS.dir = Fvector().set(0.f, 0.f, 1.f);
    HS.power = 1.f;
    HS.boneID = smart_cast<IKinematics*>((const_cast<CEntityAlive*>(enemy))->Visual())->LL_GetBoneRoot();
    HS.p_in_bone_space = Fvector().set(0.f, 0.f, 0.f);
    HS.impulse = 1.f;
    HS.hit_type = ALife::eHitTypeWound;
    Level().Post(GameEvent::Hit(enemy->ID(), HS));
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionPauseAfterKill
//////////////////////////////////////////////////////////////////////////

CStalkerActionPauseAfterKill::CStalkerActionPauseAfterKill(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionPauseAfterKill::initialize()
{
    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);
    object().CObjectHandler::set_goal(
        eObjectActionAimReady1, weapon_to_kill(&object()), u32(g_finish->rounds.x),
        u32(g_finish->rounds.y), u32(g_finish->pause.x), u32(g_finish->pause.y));
    object().sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection, true));
}

void CStalkerActionPauseAfterKill::execute()
{
    inherited::execute();

    if (!completed())
        return;

    m_storage->set_property(eWorldPropertyPausedAfterKill, false);
}
