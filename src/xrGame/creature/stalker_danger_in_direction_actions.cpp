////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_in_direction_actions.cpp
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger in direction actions classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_danger_in_direction_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/GameObject.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "creature/object_handler.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "base/stalker_decision_space.h"
#include "creature/memory_manager.h"
#include "creature/danger_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/cover_point.h"
#include "creature/cover_evaluators.h"
#include "base/ai_space.h"
#include "creature/cover_manager.h"
#include "creature/stalker_movement_restriction.h"
#include "creature/da_ai_search.h"
#include "creature/action_base.h"
#include "creature/action_script_base.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "creature/danger_object.h"
#include "creature/member_order.h"
#include "base/memory_space.h"
#include "creature/movement_manager.h"
#include "base/property_storage.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrEngine/ObjectRef.h"
#include "creature/stalker_data.h"

using namespace StalkerDecisionSpace;

extern float current_cover(CAI_Stalker* object);

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerInDirectionTakeCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerInDirectionTakeCover::CStalkerActionDangerInDirectionTakeCover(
    CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerInDirectionTakeCover::initialize()
{
    inherited::initialize();

    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_movement_type(::Random.randI(2) ? eMovementTypeRun : eMovementTypeWalk);
    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = object().memory().danger().selected()->position().distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);
}

void CStalkerActionDangerInDirectionTakeCover::execute()
{
    inherited::execute();

    if (!object().memory().danger().selected())
        return;

    // Investigation: an NPC advancing straight at the source, or already on its way there, takes no cover first.
    if (DaAi::Search::investigate_skip_cover(object()))
    {
        m_storage->set_property(eWorldPropertyInCover, true);
        return;
    }

    Fvector position = object().memory().danger().selected()->position();

    object().sight().setup(CSightAction(SightManager::eSightTypePosition, position, true));

    object().m_ce_best->setup(
        position, g_stalker_cover->enemy_nearest, g_stalker_cover->enemy_farthest, g_stalker_cover->enemy_nearest);
    const CCoverPoint* point = ai().cover_manager().best_cover(
        object().Position(), g_stalker_cover->around, *object().m_ce_best, CStalkerMovementRestrictor(m_object, true));
    if (!point)
    {
        object().m_ce_best->setup(
            position, g_stalker_cover->enemy_nearest, g_stalker_cover->enemy_farthest, g_stalker_cover->enemy_nearest);
        point = ai().cover_manager().best_cover(
            object().Position(), g_stalker_cover->farther_around, *object().m_ce_best,
            CStalkerMovementRestrictor(m_object, true));
    }

    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
    }
    else
    {
        object().movement().set_nearest_accessible_position();
    }

    if (object()
            .movement()
            .path_completed()) // &&
        m_storage->set_property(eWorldPropertyInCover, true);
}

void CStalkerActionDangerInDirectionTakeCover::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerInDirectionLookOut
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerInDirectionLookOut::CStalkerActionDangerInDirectionLookOut(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerInDirectionLookOut::initialize()
{
    inherited::initialize();

    m_storage->set_property(eWorldPropertyUseCrouchToLookOut, !!Random.randI(2));

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);

    object().movement().set_body_state(
        m_storage->property(eWorldPropertyUseCrouchToLookOut) ? eBodyStateCrouch : eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_nearest_accessible_position();

    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = object().memory().danger().selected()->position().distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);

    set_inertia_time(g_stalker_danger->looks_out_for);
}

void CStalkerActionDangerInDirectionLookOut::execute()
{
    inherited::execute();

    //Alundaio: This action should verify the danger object exists; sanity
    if (!object().memory().danger().selected())
        return;
    //Alundaio: END

    if (DaAi::Search::investigate_skip_cover(object()))
    {
        m_storage->set_property(eWorldPropertyLookedOut, true);
        return;
    }

    Fvector position = object().memory().danger().selected()->position();

    object().sight().setup(CSightAction(SightManager::eSightTypePosition, position, true));

    if (current_cover(m_object) >= g_stalker_combat->looks_out_from)
    {
        object().movement().set_nearest_accessible_position();
        m_storage->set_property(eWorldPropertyLookedOut, true);
        return;
    }

    object().m_ce_close->setup(
        position, g_stalker_cover->enemy_nearest, g_stalker_cover->enemy_farthest, g_stalker_cover->enemy_nearest);
    const CCoverPoint* point = ai().cover_manager().best_cover(
        object().Position(), g_stalker_cover->around, *object().m_ce_close,
        CStalkerMovementRestrictor(m_object, true, false));
    if (!point || (point->position().similar(object().Position()) && object().movement().path_completed()))
    {
        object().m_ce_close->setup(
            position, g_stalker_cover->enemy_nearest, g_stalker_cover->enemy_farthest, g_stalker_cover->enemy_nearest);
        point = ai().cover_manager().best_cover(
            object().Position(), g_stalker_cover->farther_around, *object().m_ce_close,
            CStalkerMovementRestrictor(m_object, true, false));
    }

    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
    }
    else
        object().movement().set_nearest_accessible_position();

    if (point && point->position().similar(object().Position(), g_stalker_danger->at_cover) &&
        object().movement().path_completed())
    {
        m_storage->set_property(eWorldPropertyLookedOut, true);
        object().movement().set_nearest_accessible_position();
    }
}

void CStalkerActionDangerInDirectionLookOut::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerInDirectionHoldPosition
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerInDirectionHoldPosition::CStalkerActionDangerInDirectionHoldPosition(
    CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerInDirectionHoldPosition::initialize()
{
    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_nearest_accessible_position();
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(
        m_storage->property(eWorldPropertyUseCrouchToLookOut) ? eBodyStateCrouch : eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);

    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = object().memory().danger().selected()->position().distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);

    set_inertia_time(Random.randI(g_stalker_danger->holds.x, g_stalker_danger->holds.y));
}

void CStalkerActionDangerInDirectionHoldPosition::execute()
{
    inherited::execute();

    //Alundaio:
    if (!object().memory().danger().selected())
        return;
    //-Alundaio

    Fvector position = object().memory().danger().selected()->position();

    if (current_cover(m_object) < g_stalker_combat->looks_out_from)
        m_storage->set_property(eWorldPropertyLookedOut, false);

    object().sight().setup(CSightAction(SightManager::eSightTypePosition, position, true));

    // Investigation by the profile (who goes, who covers, who waits); the stock detour quota with the feature off.
    if (DaAi::Search::investigate_leave(
            object(), completed(), completed() && object().agent_manager().member().can_detour()))
    {
        m_storage->set_property(eWorldPropertyPositionHolded, true);
        m_storage->set_property(eWorldPropertyInCover, false);
    }

    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = position.distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);
}

void CStalkerActionDangerInDirectionHoldPosition::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerInDirectionDetour
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerInDirectionDetour::CStalkerActionDangerInDirectionDetour(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerInDirectionDetour::initialize()
{
    inherited::initialize();

    object().agent_manager().member().member(&object()).detour(true);
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_mental_state(eMentalStateDanger);
    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = object().memory().danger().selected()->position().distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);
    object().agent_manager().member().member(m_object).cover(nullptr);
}

void CStalkerActionDangerInDirectionDetour::execute()
{
    inherited::execute();

    if (!object().memory().danger().selected())
        return;

    if (DaAi::Search::investigate_skip_detour(object()))
    {
        m_storage->set_property(eWorldPropertyEnemyDetoured, true);
        return;
    }

    if (!object().memory().danger().selected()->object())
        return;

    CMemoryInfo mem_object = object().memory().memory(object().memory().danger().selected()->object());

    if (!mem_object.m_object)
        return;

    Fvector position = object().memory().danger().selected()->position();

    if (object().movement().path_completed())
    {
        object().m_ce_angle->setup(position, g_stalker_cover->enemy_nearest, object().ffGetRange(),
            mem_object.m_object_params.m_level_vertex_id);
        const CCoverPoint* point = ai().cover_manager().best_cover(
            object().Position(), g_stalker_cover->around, *object().m_ce_angle,
            CStalkerMovementRestrictor(m_object, true));
        if (!point)
        {
            object().m_ce_angle->setup(position, g_stalker_cover->enemy_nearest, object().ffGetRange(),
                mem_object.m_object_params.m_level_vertex_id);
            point = ai().cover_manager().best_cover(
                object().Position(), g_stalker_cover->farther_around, *object().m_ce_angle,
                CStalkerMovementRestrictor(m_object, true));
        }

        if (point)
        {
            object().movement().set_level_dest_vertex(point->level_vertex_id());
            object().movement().set_desired_position(&point->position());
        }
        else
            object().movement().set_nearest_accessible_position();

        if (object().movement().path_completed())
            m_storage->set_property(eWorldPropertyEnemyDetoured, true);
    }

    object().sight().setup(CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position, true));
}

void CStalkerActionDangerInDirectionDetour::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerInDirectionSearch
//////////////////////////////////////////////////////////////////////////

CStalkerActionDangerInDirectionSearch::CStalkerActionDangerInDirectionSearch(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDangerInDirectionSearch::initialize()
{
    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_mental_state(eMentalStateDanger);

    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = object().memory().danger().selected()->position().distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);

    object().agent_manager().member().member(m_object).cover(nullptr);
}

void CStalkerActionDangerInDirectionSearch::execute()
{
    inherited::execute();

    if (!object().memory().danger().selected())
        return;

    // Investigation: walk to the spot itself and look into it; the NPC's own eyes end it.
    if (const DaAi::Investigation* investigation = DaAi::Search::investigating(object()))
    {
        const Fvector spot = investigation->spot;
        const u32 vertex = investigation->vertex;
        if (DaAi::Search::investigate_check(object()))
            return;

        auto& movement = object().movement();
        if (movement.accessible(vertex))
        {
            movement.set_level_dest_vertex(vertex);
            movement.set_desired_position(nullptr);
        }
        else
            movement.set_nearest_accessible_position(spot, vertex);
        movement.set_movement_type(eMovementTypeWalk);
        // A crouch needs a mind other than free (asserted), whatever changed it since initialize.
        movement.set_mental_state(eMentalStateDanger);
        movement.set_body_state(DaAi::Search::sneak(object(), spot) ? eBodyStateCrouch : eBodyStateStand);
        object().sight().setup(
            CSightAction(SightManager::eSightTypePosition,
                Fvector().set(spot.x, spot.y + g_stalker_danger->searches_at, spot.z), true));
        return;
    }

    if (!object().memory().danger().selected()->object())
        return;

    CMemoryInfo mem_object = object().memory().memory(object().memory().danger().selected()->object());

    if (!mem_object.m_object)
        return;

    Fvector position = object().memory().danger().selected()->position();

    if (object().movement().path_completed())
    {
        object().m_ce_ambush->setup(position, mem_object.m_self_params.m_position, g_stalker_cover->enemy_nearest);
        const CCoverPoint* point = ai().cover_manager().best_cover(
            position, g_stalker_cover->around, *object().m_ce_ambush, CStalkerMovementRestrictor(m_object, true));
        if (!point)
        {
            object().m_ce_ambush->setup(position, mem_object.m_self_params.m_position, g_stalker_cover->enemy_nearest);
            point = ai().cover_manager().best_cover(
                position, g_stalker_cover->farther_around, *object().m_ce_ambush,
                CStalkerMovementRestrictor(m_object, true));
        }

        if (point)
        {
            object().movement().set_level_dest_vertex(point->level_vertex_id());
            object().movement().set_desired_position(&point->position());
        }
        else
            object().movement().set_nearest_accessible_position();

        if (object().movement().path_completed() && completed())
        {
            if (object().memory().danger().selected()->object())
                object().memory().enable(object().memory().danger().selected()->object(), false);
            else
                object().memory().danger().time_line(Device.dwTimeGlobal);
        }
    }

    object().sight().setup(CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position, true));
}

void CStalkerActionDangerInDirectionSearch::finalize() { inherited::finalize(); }
