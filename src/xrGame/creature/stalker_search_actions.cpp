////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_search_actions.cpp
//	Created 	: 25.03.2004
//  Modified 	: 08.10.2007
//	Author		: Dmitriy Iassenev
//	Description : stalker search enemy action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_search_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/movement_manager_space.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/sight_manager.h"
#include "creature/cover_evaluators.h"
#include "creature/cover_manager.h"
#include "creature/stalker_movement_restriction.h"
#include "creature/cover_point.h"
#include "base/detail_path_manager_space.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_search.h"
#include "creature/da_ai_tactics.h"
#include "creature/action_base.h"
#include "creature/action_script_base.h"
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "creature/member_order.h"
#include "base/memory_space.h"
#include "creature/movement_manager.h"
#include "base/property_storage.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "base/stalker_decision_space.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrEngine/ObjectRef.h"
#include "creature/stalker_data.h"

using namespace StalkerSpace;
using namespace StalkerDecisionSpace;

namespace
{
// configs\engine\stalker_combat.ltx
struct SearchData
{
    float looks_at;
    u32 forgets_after; // ms

    void Read(const Tuning::Section& in)
    {
        in(looks_at, "looks_at");
        in(forgets_after, "forgets_after");
    }
};
const Tuning::Table<SearchData> g_search{"engine_stalker_search"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CStalkerActionReachEnemyLocation
//////////////////////////////////////////////////////////////////////////

CStalkerActionReachEnemyLocation::CStalkerActionReachEnemyLocation(
    CAI_Stalker* object, CPropertyStorage* combat_storage, LPCSTR action_name)
    : inherited(object, action_name), m_combat_storage(combat_storage)
{
}

void CStalkerActionReachEnemyLocation::initialize()
{
    inherited::initialize();
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);

    aim_ready();

    object().agent_manager().member().member(m_object).cover(nullptr);

    m_last_hit_time = DaAi::Know::hit_time(object(), object().memory().enemy().selected());

}

void CStalkerActionReachEnemyLocation::finalize()
{
    inherited::finalize();

}

void CStalkerActionReachEnemyLocation::execute()
{
    inherited::execute();

    MemorySpace::CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

    if (!mem_object.m_object)
        return;

    if (DaAi::Know::hit_time(object(), object().memory().enemy().selected()) > m_last_hit_time)
    {
        m_combat_storage->set_property(eWorldPropertyLookedOut, false);
        m_combat_storage->set_property(eWorldPropertyPositionHolded, false);
        m_combat_storage->set_property(eWorldPropertyEnemyDetoured, false);
        return;
    }

    // The NPC's own sweep already looked into the enemy's last position.
    if (DaAi::Search::lkp_checked(object()))
    {
        m_storage->set_property(eWorldPropertyEnemyLocationReached, true);
        return;
    }

    // A crouch needs a mind other than free (asserted), whatever changed it since initialize.
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(
        DaAi::Search::sneak(object(), mem_object.m_object_params.m_position) ? eBodyStateCrouch : eBodyStateStand);

    // A short gun never walks straight at the enemy's last position over open ground: it bounds from cover to cover,
    // or holds where it is and watches it; held long enough, the position counts as watched.
    Fvector step_position;
    u32 step_vertex;
    const DaAi::Tactics::Step step =
        DaAi::Tactics::covered_step(object(), mem_object.m_object_params.m_position, step_position, step_vertex);
    if (step != DaAi::Tactics::Step::direct)
    {
        if (step == DaAi::Tactics::Step::bound)
        {
            object().movement().set_movement_type(eMovementTypeWalk);
            object().movement().set_level_dest_vertex(step_vertex);
            object().movement().set_desired_position(&step_position);
        }
        else
        {
            object().movement().set_nearest_accessible_position();
            object().movement().set_movement_type(eMovementTypeStand);
            object().movement().set_body_state(eBodyStateCrouch);
            if (step == DaAi::Tactics::Step::given_up)
                m_storage->set_property(eWorldPropertyEnemyLocationReached, true);
        }
        object().sight().setup(CSightAction(SightManager::eSightTypePosition,
            Fvector(mem_object.m_object_params.m_position).add(Fvector().set(0.f, g_search->looks_at, 0.f)), true));
        return;
    }
    object().movement().set_movement_type(eMovementTypeWalk);

    if (object().movement().path_completed())
    {
        if (object().movement().accessible(mem_object.m_object_params.m_level_vertex_id))
        {
            object().movement().set_level_dest_vertex(mem_object.m_object_params.m_level_vertex_id);
        }
        else
        {
            object().movement().set_nearest_accessible_position(
                mem_object.m_object_params.m_position, mem_object.m_object_params.m_level_vertex_id);
        }

        object().sight().setup(CSightAction(SightManager::eSightTypePosition,
            Fvector(mem_object.m_object_params.m_position).add(Fvector().set(0.f, g_search->looks_at, 0.f)),
            //				mem_object.m_object_params.m_position,
            true));

        if (object().movement().path_completed())
        {
            m_storage->set_property(eWorldPropertyEnemyLocationReached, true);

            // A quiet search makes no search barks.
            if (!DaAi::Search::quiet(object()))
                play_start_search_sound(
                    0, 0, g_stalker_pauses->after_search.most, g_stalker_pauses->after_search.least);
        }
    }
    else
    {
        object().sight().setup(CSightAction(SightManager::eSightTypePosition,
            Fvector(mem_object.m_object_params.m_position).add(Fvector().set(0.f, g_search->looks_at, 0.f)),
            //				mem_object.m_object_params.m_position,
            true));
    }
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionReachAmbushLocation
//////////////////////////////////////////////////////////////////////////

CStalkerActionReachAmbushLocation::CStalkerActionReachAmbushLocation(
    CAI_Stalker* object, CPropertyStorage* combat_storage, LPCSTR action_name)
    : inherited(object, action_name), m_combat_storage(combat_storage)
{
}

void CStalkerActionReachAmbushLocation::initialize()
{
    inherited::initialize();

    m_last_hit_time = DaAi::Know::hit_time(object(), object().memory().enemy().selected());
    m_lost_said = false;
}

void CStalkerActionReachAmbushLocation::finalize() { inherited::finalize(); }
void CStalkerActionReachAmbushLocation::execute()
{
    inherited::execute();

    MemorySpace::CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

    if (!mem_object.m_object)
        return;

    if (DaAi::Know::hit_time(object(), object().memory().enemy().selected()) > m_last_hit_time)
    {
        m_combat_storage->set_property(eWorldPropertyLookedOut, false);
        m_combat_storage->set_property(eWorldPropertyPositionHolded, false);
        m_combat_storage->set_property(eWorldPropertyEnemyDetoured, false);
        return;
    }

    object().m_ce_ambush->setup(mem_object.m_object_params.m_position, mem_object.m_self_params.m_position,
        g_stalker_cover->enemy_nearest);
    const CCoverPoint* point = ai().cover_manager().best_cover(mem_object.m_object_params.m_position,
        g_stalker_cover->around, *object().m_ce_ambush, CStalkerMovementRestrictor(m_object, true));
    if (!point)
    {
        object().m_ce_ambush->setup(mem_object.m_object_params.m_position, mem_object.m_self_params.m_position,
            g_stalker_cover->enemy_nearest);
        point = ai().cover_manager().best_cover(mem_object.m_object_params.m_position,
            g_stalker_cover->farther_around, *object().m_ce_ambush, CStalkerMovementRestrictor(m_object, true));
    }

    // A short gun reaches the ambush cover by covered bounds, or holds and watches from where it is.
    Fvector step_position;
    u32 step_vertex;
    const DaAi::Tactics::Step step = point ?
        DaAi::Tactics::covered_step(object(), point->position(), step_position, step_vertex) :
        DaAi::Tactics::Step::direct;
    if (step == DaAi::Tactics::Step::hold || step == DaAi::Tactics::Step::given_up)
    {
        object().movement().set_nearest_accessible_position();
        object().movement().set_movement_type(eMovementTypeStand);
        if (step == DaAi::Tactics::Step::given_up)
            m_storage->set_property(eWorldPropertyAmbushLocationReached, true);
        return;
    }
    object().movement().set_movement_type(eMovementTypeWalk);
    if (step == DaAi::Tactics::Step::bound)
    {
        object().movement().set_level_dest_vertex(step_vertex);
        object().movement().set_desired_position(&step_position);
        return;
    }
    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
    }
    else
        object().movement().set_nearest_accessible_position();

    if (!object().movement().path_completed())
    {
        // Once per walk: a destination never reached (one in an anomaly) repeated it every 10 s.
        if (!m_lost_said && !DaAi::Search::quiet(object()))
        {
            play_enemy_lost_sound(
                0, 0, g_stalker_pauses->after_enemy_lost.most, g_stalker_pauses->after_enemy_lost.least);
            m_lost_said = true;
        }
        return;
    }

    m_storage->set_property(eWorldPropertyAmbushLocationReached, true);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionHoldAmbushLocation
//////////////////////////////////////////////////////////////////////////

CStalkerActionHoldAmbushLocation::CStalkerActionHoldAmbushLocation(
    CAI_Stalker* object, CPropertyStorage* combat_storage, LPCSTR action_name)
    : inherited(object, action_name), m_combat_storage(combat_storage)
{
}

void CStalkerActionHoldAmbushLocation::initialize()
{
    inherited::initialize();

    m_last_hit_time = DaAi::Know::hit_time(object(), object().memory().enemy().selected());

    // Stock relied on the combat mind of the action before; one that surrendered (morale) comes here with a free mind,
    // and a crouch with a free mind is asserted.
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateCrouch);
    object().sight().setup(CSightAction(SightManager::eSightTypeCoverLookOver, true));
}

void CStalkerActionHoldAmbushLocation::finalize() { inherited::finalize(); }
void CStalkerActionHoldAmbushLocation::execute()
{
    inherited::execute();

    MemorySpace::CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

    if (!mem_object.m_object)
        return;

    if (DaAi::Know::hit_time(object(), object().memory().enemy().selected()) > m_last_hit_time)
    {
        m_combat_storage->set_property(eWorldPropertyLookedOut, false);
        m_combat_storage->set_property(eWorldPropertyPositionHolded, false);
        m_combat_storage->set_property(eWorldPropertyEnemyDetoured, false);
        return;
    }

    if (!completed())
        return;

    // The search gives up by its own profile timer, staggered per NPC, instead of right after the hold.
    if (DaAi::Search::on_hold_complete(object()))
        return;

    // Only an enemy nobody has seen for long is given up.
    if (Device.dwTimeGlobal < mem_object.m_last_level_time + g_search->forgets_after)
        return;

    object().memory().enable(object().memory().enemy().selected(), false);
}
