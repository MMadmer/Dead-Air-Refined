////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_alife_task_actions.cpp
//	Created 	: 25.10.2004
//  Modified 	: 25.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker alife task action classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "creature/stalker_alife_task_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "item/inventory_item.h"
#include "item/Weapon.h"
#include "object/GameObject.h"
#include "item/Inventory.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "base/stalker_decision_space.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "alife/game_location_selector.h"
#include "creature/sight_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "base/ai_space.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_human_brain.h"
#include "alife/alife_smart_terrain_task.h"
#include "creature/action_base.h"
#include "creature/action_script_base.h"
#include "base/ai_monster_space.h"
#include "alife/alife_simulator_base.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/selection_type.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/sound_player.h"
#include "creature/stalker_movement_manager_base.h"
#include "alife/alife_monster_brain.h"
#include "alife/xrServer_Objects_ALife.h"
#include "creature/stalker_data.h"

using namespace StalkerSpace;
using namespace StalkerDecisionSpace;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionSolveZonePuzzle
//////////////////////////////////////////////////////////////////////////

CStalkerActionSolveZonePuzzle::CStalkerActionSolveZonePuzzle(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionSolveZonePuzzle::initialize()
{
    inherited::initialize();

    m_stop_weapon_handling_time = Device.dwTimeGlobal;
    if (object().inventory().ActiveItem() && object().best_weapon() &&
        (object().inventory().ActiveItem()->object().ID() == object().best_weapon()->object().ID()))
        m_stop_weapon_handling_time +=
            Random.randI(g_stalker_idle->weapon_ready_for.x, g_stalker_idle->weapon_ready_for.y);

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeGamePath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_mental_state(eMentalStateFree);
    object().sight().setup(CSightAction(SightManager::eSightTypeCover, false, true));
}

void CStalkerActionSolveZonePuzzle::finalize()
{
    inherited::finalize();

    if (!object().g_Alive())
        return;

    object().sound().remove_active_sounds(u32(eStalkerSoundMaskNoHumming));
}

void CStalkerActionSolveZonePuzzle::execute()
{
    inherited::execute();

    if (Device.dwTimeGlobal >= m_stop_weapon_handling_time)
        if (!object().best_weapon())
            object().CObjectHandler::set_goal(eObjectActionIdle);
        else
            object().CObjectHandler::set_goal(eObjectActionStrapped, object().best_weapon());
    else
        object().CObjectHandler::set_goal(eObjectActionIdle, object().best_weapon());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionSmartTerrain
//////////////////////////////////////////////////////////////////////////

CStalkerActionSmartTerrain::CStalkerActionSmartTerrain(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
    set_inertia_time(g_stalker_idle->keeps_task);
}

void CStalkerActionSmartTerrain::initialize()
{
    inherited::initialize();
    object().movement().set_desired_direction(nullptr);
    object().movement().game_selector().set_selection_type(eSelectionTypeMask);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_mental_state(eMentalStateFree);
    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection));

    if (!object().best_weapon())
    {
        object().CObjectHandler::set_goal(eObjectActionIdle);
        return;
    }

    object().CObjectHandler::set_goal(eObjectActionIdle);

    CWeapon* best_weapon = smart_cast<CWeapon*>(object().best_weapon());
    if (object().CObjectHandler::weapon_strapped(best_weapon))
        return;

    object().CObjectHandler::set_goal(eObjectActionIdle, object().best_weapon());
}

void CStalkerActionSmartTerrain::finalize()
{
    inherited::finalize();
    object().movement().game_selector().set_selection_type(eSelectionTypeRandomBranching);
}

void CStalkerActionSmartTerrain::execute()
{
    inherited::execute();

    if (completed())
        object().CObjectHandler::set_goal(eObjectActionStrapped, object().best_weapon());

    object().sound().play(
        eStalkerSoundHumming, g_stalker_pauses->before_humming.most, g_stalker_pauses->before_humming.least);

    CSE_ALifeHumanAbstract* stalker =
        smart_cast<CSE_ALifeHumanAbstract*>(ai().alife().objects().object(m_object->ID()));
    VERIFY(stalker);
    VERIFY(stalker->m_smart_terrain_id != 0xffff);

    CALifeSmartTerrainTask* task = stalker->brain().smart_terrain().task(stalker);
    THROW2(task, "Smart terrain is assigned but returns no task");
    if (object().ai_location().game_vertex_id() != task->game_vertex_id())
    {
        object().movement().set_path_type(MovementManager::ePathTypeGamePath);
        object().movement().set_game_dest_vertex(task->game_vertex_id());
        return;
    }

    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    if (object().movement().accessible(task->level_vertex_id()))
    {
        object().movement().set_level_dest_vertex(task->level_vertex_id());
        Fvector temp = task->position();
        object().movement().set_desired_position(&temp);
        return;
    }

    object().movement().set_nearest_accessible_position(task->position(), task->level_vertex_id());
}
