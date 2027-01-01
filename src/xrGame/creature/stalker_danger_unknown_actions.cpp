////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_unknown_actions.cpp
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger unknown actions classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_danger_unknown_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "creature/object_handler.h"
#include "base/movement_manager_space.h"
#include "base/stalker_decision_space.h"
#include "creature/memory_manager.h"
#include "creature/danger_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/agent_location_manager.h"
#include "creature/cover_point.h"
#include "creature/danger_cover_location.h"
#include "creature/action_base.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "base/detail_path_manager_space.h"
#include "creature/member_order.h"
#include "creature/movement_manager.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_data.h"

using namespace StalkerDecisionSpace;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerUnknownTakeCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerUnknownTakeCover::CStalkerActionDangerUnknownTakeCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerUnknownTakeCover::initialize()
{
    inherited::initialize();

    set_property(eWorldPropertyCoverReached, false);
    set_property(eWorldPropertyLookedAround, false);

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);

    m_direction_sight = !!::Random.randI(2);
}

void CStalkerActionDangerUnknownTakeCover::execute()
{
    inherited::execute();

    if (!object().memory().danger().selected())
        return;

    const CCoverPoint* point = object().agent_manager().member().member(&object()).cover();
    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
    }
    else
        object().movement().set_nearest_accessible_position();

    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon());

    if (!object().movement().path_completed())
    {
        object().movement().set_body_state(eBodyStateStand);
        object().movement().set_movement_type(eMovementTypeRun);
        if (!m_direction_sight || !object().movement().distance_to_destination_greater(g_stalker_danger->sprints_over))
            object().sight().setup(CSightAction(SightManager::eSightTypeCover, true, true));
        else
            object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, true, true));
        return;
    }

    set_property(eWorldPropertyCoverReached, true);
}

void CStalkerActionDangerUnknownTakeCover::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerUnknownLookAround
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerUnknownLookAround::CStalkerActionDangerUnknownLookAround(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerUnknownLookAround::initialize()
{
    set_inertia_time(g_stalker_danger->stays_after);

    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_movement_type(eMovementTypeStand);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateCrouch);
}

void CStalkerActionDangerUnknownLookAround::execute()
{
    inherited::execute();

    if (!object().memory().danger().selected())
        return;

    if (fsimilar(object().movement().body_orientation().target.yaw, object().movement().body_orientation().current.yaw))
        object().sight().setup(CSightAction(SightManager::eSightTypeCoverLookOver, true));
    else
        object().sight().setup(CSightAction(SightManager::eSightTypeCover, true));

    if (completed())
        set_property(eWorldPropertyLookedAround, true);
}

void CStalkerActionDangerUnknownLookAround::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerUnknownSearch
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerUnknownSearch::CStalkerActionDangerUnknownSearch(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerUnknownSearch::initialize() { inherited::initialize(); }
void CStalkerActionDangerUnknownSearch::execute()
{
    inherited::execute();

    if (object().agent_manager().member().member(&object()).cover())
    {
        object().agent_manager().location().add(
            xr_new<CDangerCoverLocation>(object().agent_manager().member().member(&object()).cover(), Device.dwTimeGlobal,
                g_stalker_danger->left_cover_for, g_stalker_danger->left_cover_around));
        return;
    }

    set_property(eWorldPropertyCoverReached, false);
    set_property(eWorldPropertyLookedAround, false);
}

void CStalkerActionDangerUnknownSearch::finalize() { inherited::finalize(); }
