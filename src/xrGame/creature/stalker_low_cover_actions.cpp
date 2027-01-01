////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_low_cover_actions.cpp
//	Created 	: 05.09.2007
//  Modified 	: 05.09.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker low cover actions
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_low_cover_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/sight_manager.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/memory_space.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "base/stalker_decision_space.h"
#include "creature/sound_player.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "object/GameObject.h"
#include "creature/stalker_combat_planner.h"
#include "creature/stalker_planner.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_tactics.h"
#include "creature/action_base.h"
#include "creature/action_planner.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "base/property_storage.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_data.h"
#include "xrEngine/ObjectRef.h"

using namespace StalkerDecisionSpace;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetReadyToKillLowCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionGetReadyToKillLowCover::CStalkerActionGetReadyToKillLowCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionGetReadyToKillLowCover::initialize()
{
    inherited::initialize();

    object().brain().affect_cover(true);
}

void CStalkerActionGetReadyToKillLowCover::execute()
{
    inherited::execute();

    // A crouch needs a mind other than free (asserted); a surrendered NPC (morale) keeps a free one.
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateCrouch);
    object().sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));
    aim_ready_force_full();
}

void CStalkerActionGetReadyToKillLowCover::finalize()
{
    inherited::finalize();

    object().brain().affect_cover(false);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillEnemyLowCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionKillEnemyLowCover::CStalkerActionKillEnemyLowCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionKillEnemyLowCover::initialize()
{
    inherited::initialize();

    object().movement().set_body_state(eBodyStateStand);

    object().brain().affect_cover(true);

    play_attack_sound(0, 0, g_stalker_pauses->after_attack.most, g_stalker_pauses->after_attack.least);
}

void CStalkerActionKillEnemyLowCover::execute()
{
    inherited::execute();

    object().sight().setup(CSightAction(object().memory().enemy().selected(), true, true));

    fire();

    if (!object().memory().enemy().selected())
        return;

    CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

    if (!mem_object.m_object)
        return;

    object().best_cover(mem_object.m_object_params.m_position);
}

void CStalkerActionKillEnemyLowCover::finalize()
{
    inherited::finalize();

    object().brain().affect_cover(false);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionHoldPositionLowCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionHoldPositionLowCover::CStalkerActionHoldPositionLowCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionHoldPositionLowCover::initialize()
{
    inherited::initialize();

    object().brain().affect_cover(true);

    object().movement().set_body_state(eBodyStateStand);

    aim_ready();

    set_inertia_time(Random.randI(g_stalker_combat->holds.x, g_stalker_combat->holds.y));
}

void CStalkerActionHoldPositionLowCover::execute()
{
    inherited::execute();

    CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

    if (!mem_object.m_object)
        return;

    object().sight().setup(CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position, true));

    if (completed())
    {
        if (object().agent_manager().member().can_detour(object()) ||
            !object().agent_manager().member().cover_detouring(object()) || !fire_make_sense())
        {
            CStalkerCombatPlanner& planner = smart_cast<CStalkerCombatPlanner&>(object().brain().current_action());
            planner.CScriptActionPlanner::m_storage.set_property(eWorldPropertyLookedOut, true);
            planner.CScriptActionPlanner::m_storage.set_property(eWorldPropertyPositionHolded, true);
            planner.CScriptActionPlanner::m_storage.set_property(eWorldPropertyInCover, false);
        }
    }

    if (object().agent_manager().member().cover_detouring(object()) && fire_make_sense())
    {
        // The mate who needs cover asks for it; a holder covering him keeps quiet.
        if (!DaAi::Tactics::quiet_cover_fire(object()))
        {
            const auto& before = g_stalker_pauses->before_need_backup;
            const auto& after = g_stalker_pauses->after_need_backup;
            object().sound().play(
                StalkerSpace::eStalkerSoundNeedBackup, before.most, before.least, after.most, after.least);
        }
        // Suppression aims at the own last-seen point, never at a refreshed belief (F5).
        if (Fvector point; !DaAi::Know::sees_now(object(), mem_object.m_object) &&
            DaAi::Tactics::suppress_point(object(), point))
            object().sight().setup(CSightAction(SightManager::eSightTypePosition, point, true));
        fire();
    }
    else
    {
        aim_ready();
    }

    if (object().memory().enemy().selected())
    {
        CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

        if (mem_object.m_object)
        {
            object().best_cover(mem_object.m_object_params.m_position);
        }
    }
}

void CStalkerActionHoldPositionLowCover::finalize()
{
    inherited::finalize();

    object().brain().affect_cover(false);
}
