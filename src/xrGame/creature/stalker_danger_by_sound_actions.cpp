////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_by_sound_actions.cpp
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger by sound actions classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_danger_by_sound_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "creature/object_handler.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "base/ai_monster_space.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerBySoundTakeCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerBySoundTakeCover::CStalkerActionDangerBySoundTakeCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerBySoundTakeCover::initialize()
{
    inherited::initialize();
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_nearest_accessible_position();
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);
    object().movement().set_mental_state(eMentalStateDanger);
    object().sight().setup(SightManager::eSightTypeCurrentDirection);
    object().CObjectHandler::set_goal(eObjectActionIdle);
}

void CStalkerActionDangerBySoundTakeCover::execute() { inherited::execute(); }
void CStalkerActionDangerBySoundTakeCover::finalize() { inherited::finalize(); }
