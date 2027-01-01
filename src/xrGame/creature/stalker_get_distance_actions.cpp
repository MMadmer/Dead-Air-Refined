////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_get_distance_actions.cpp
//	Created 	: 25.07.2007
//  Modified 	: 25.07.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker get distance action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_get_distance_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "base/memory_space.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/cover_evaluators.h"
#include "creature/cover_manager.h"
#include "creature/stalker_movement_restriction.h"
#include "creature/cover_point.h"
#include "base/stalker_decision_space.h"
#include "object/GameObject.h"
#include "object/visual_memory_manager.h"
#include "creature/agent_manager.h"
#include "creature/agent_location_manager.h"
#include "creature/da_ai_tactics.h"
#include "creature/action_base.h"
#include "creature/action_script_base.h"
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/property_storage.h"
#include "level/restricted_object.h"
#include "creature/setup_manager.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_data.h"

namespace
{
// configs\engine\stalker_combat.ltx
struct WaitsData
{
    Ivector2 waits; // ms

    void Read(const Tuning::Section& in) { in(waits, "waits", 0, type_max<s32>); }
};
const Tuning::Table<WaitsData> g_waits{"engine_stalker_get_distance"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CStalkerActionRunToCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionRunToCover::CStalkerActionRunToCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionRunToCover::initialize()
{
    inherited::initialize();

    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_movement_type(DaAi::Tactics::may_run(object()) ? eMovementTypeRun : eMovementTypeWalk);
    object().movement().set_body_state(eBodyStateStand);

    object().set_goal(eObjectActionIdle, object().best_weapon());
    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection));

    // Doctrine: bound to the cover of the covered approach; without one the NPC stays and never runs at the enemy.
    if (const CCoverPoint* cover{}; DaAi::Tactics::approach_begin(object(), cover))
    {
        if (!cover)
        {
            object().movement().set_movement_type(eMovementTypeStand);
            object().movement().set_nearest_accessible_position();
            return;
        }
        object().agent_manager().location().make_suitable(&object(), cover);
        setup_cover(*cover);
        return;
    }

    MemorySpace::CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());
    Fvector position = mem_object.m_object_params.m_position;
    object().m_ce_close->setup(position, 0.f, object().Position().distance_to(position),
        g_stalker_cover->enemy_nearest);
    const CCoverPoint* point = ai().cover_manager().best_cover(
        object().Position(), g_stalker_cover->around, *object().m_ce_close, CStalkerMovementRestrictor(m_object, true));
    if (!point)
    {
        object().m_ce_close->setup(position, 0.f, object().Position().distance_to(position),
            g_stalker_cover->enemy_nearest);
        point = ai().cover_manager().best_cover(
            object().Position(), g_stalker_cover->farther_around, *object().m_ce_close,
            CStalkerMovementRestrictor(m_object, true));
    }

    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
        return;
    }

    if (object().movement().restrictions().accessible(mem_object.m_object_params.m_level_vertex_id))
    {
        object().movement().set_level_dest_vertex(mem_object.m_object_params.m_level_vertex_id);
        object().movement().set_desired_position(&mem_object.m_object_params.m_position);
        return;
    }

    object().movement().set_nearest_accessible_position(
        mem_object.m_object_params.m_position, mem_object.m_object_params.m_level_vertex_id);
}

void CStalkerActionRunToCover::execute()
{
    inherited::execute();

    if (!object().memory().visual().visible_now(object().memory().enemy().selected()))
    {
        object().set_goal(eObjectActionIdle, object().best_weapon());
        object().sight().setup(CSightAction(SightManager::eSightTypePathDirection));
    }
    else
    {
        object().sight().setup(CSightAction(object().memory().enemy().selected(), true, true, false));
        fire();
    }

    if (!object().movement().path_completed() && DaAi::Tactics::approach_running(object()))
        return;

    m_storage->set_property(StalkerDecisionSpace::eWorldPropertyInCover, true);
}

void CStalkerActionRunToCover::finalize()
{
    inherited::finalize();
    DaAi::Tactics::approach_end(object());
}
//////////////////////////////////////////////////////////////////////////
// CStalkerActionWaitInCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionWaitInCover::CStalkerActionWaitInCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionWaitInCover::initialize()
{
    inherited::initialize();

    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_movement_type(eMovementTypeStand);

    if (object().movement().body_state() == eBodyStateStand)
        object().movement().set_body_state(::Random.randI(2) ? eBodyStateCrouch : eBodyStateStand);
    else
        object().movement().set_body_state(eBodyStateCrouch);

    object().set_goal(eObjectActionIdle, object().best_weapon());
    object().sight().clear();
    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));

    set_inertia_time(::Random.randI(g_waits->waits.x, g_waits->waits.y));
}

void CStalkerActionWaitInCover::execute()
{
    inherited::execute();

    if (!completed() && !object().memory().visual().visible_now(object().memory().enemy().selected()))
        return;

    m_storage->set_property(StalkerDecisionSpace::eWorldPropertyInCover, false);
}

void CStalkerActionWaitInCover::finalize()
{
    inherited::finalize();
    m_storage->set_property(StalkerDecisionSpace::eWorldPropertyInCover, false);
    object().best_cover_invalidate();
}
