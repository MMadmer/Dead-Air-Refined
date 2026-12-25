#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_eat.h"
#include "creature/ai/monsters/states/state_data.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/states/monster_state_eat_eat.h"
#include "creature/ai/monsters/states/monster_state_eat_drag.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/PHMovementControl.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"

#ifdef _DEBUG
#include "object/Level.h"
#include "level/level_debug.h"
#endif

std::span<const StateNode> CStateMonsterEat::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPoint>(eStateEat_CorpseApproachRun),
        state_node<CStateMonsterMoveToPoint>(eStateEat_CorpseApproachWalk),
        state_node<CStateMonsterCustomAction>(eStateEat_CheckCorpse),
        state_node<CStateMonsterEating>(eStateEat_Eat),
        state_node<CStateMonsterHideFromPoint>(eStateEat_WalkAway),
        state_node<CStateMonsterCustomAction>(eStateEat_Rest),
        state_node<CStateMonsterDrag>(eStateEat_Drag),
    };
    return nodes;
}

void CStateMonsterEat::reinit()
{
    inherited::reinit();

    m_time_last_eat = 0;
}

void CStateMonsterEat::initialize()
{
    inherited::initialize();
    corpse = object->CorpseMan.get_corpse();

    monster_squad().get_squad(object)->hold_corpse(object, corpse);
}

void CStateMonsterEat::finalize()
{
    inherited::finalize();

    monster_squad().get_squad(object)->leave_corpse(object);
}

void CStateMonsterEat::critical_finalize()
{
    inherited::critical_finalize();

    monster_squad().get_squad(object)->leave_corpse(object);
}

void CStateMonsterEat::reselect_state()
{
    if (prev_substate == u32(-1))
    {
        select_state(eStateEat_CorpseApproachRun);
        return;
    }
    if (prev_substate == eStateEat_CorpseApproachRun)
    {
        select_state(eStateEat_CheckCorpse);
        return;
    }

    if (prev_substate == eStateEat_CheckCorpse)
    {
        if (object->kind().traits.drags_corpses)
        {
            select_state(eStateEat_Drag);
        }
        else
        {
            if (get_state(eStateEat_Eat)->check_start_conditions())
                select_state(eStateEat_Eat);
            else
                select_state(eStateEat_CorpseApproachWalk);
        }
        return;
    }

    if (prev_substate == eStateEat_Drag)
    {
        if (get_state(eStateEat_Eat)->check_start_conditions())
            select_state(eStateEat_Eat);
        else
            select_state(eStateEat_CorpseApproachWalk);
        return;
    }

    if (prev_substate == eStateEat_Eat)
    {
        m_time_last_eat = time();

        if (!hungry())
            select_state(eStateEat_WalkAway);
        else
            select_state(eStateEat_CorpseApproachWalk);
        return;
    }

    if (prev_substate == eStateEat_CorpseApproachWalk)
    {
        if (get_state(eStateEat_Eat)->check_start_conditions())
            select_state(eStateEat_Eat);
        else
            select_state(eStateEat_CorpseApproachWalk);
        return;
    }

    if (prev_substate == eStateEat_WalkAway)
    {
        select_state(eStateEat_Rest);
        return;
    }
    if (prev_substate == eStateEat_Rest)
    {
        select_state(eStateEat_Rest);
        return;
    }
}

void CStateMonsterEat::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateEat_CorpseApproachRun)
    {
        Fvector nearest_bone_pos;
        const CEntityAlive* corpse = object->CorpseMan.get_corpse();
        if (corpse->m_pPhysicsShell == nullptr || !corpse->m_pPhysicsShell->isActive())
        {
            nearest_bone_pos = corpse->Position();
        }
        else
            nearest_bone_pos = object->character_physics_support()->movement()->PHCaptureGetNearestElemPos(corpse);

#ifdef _DEBUG // XXX: Not sure, but maybe this should be under DEBUG, not _DEBUG
        DBG().level_info(this).clear();
        Fvector pos1;
        pos1.set(nearest_bone_pos);
        pos1.y += 20.f;

        DBG().level_info(this).add_item(nearest_bone_pos, pos1, COLOR_GREEN);
#endif
        SStateDataMoveToPoint data;
        data.point = nearest_bone_pos;
        data.vertex = u32(-1);
        data.action.action = ACT_RUN;
        data.accelerated = true;
        data.braking = true;
        data.accel_type = eAT_Calm;
        data.completion_dist = object->db().m_fDistToCorpse;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStateEat_CheckCorpse)
    {
        SStateDataAction data;
        data.action = ACT_STAND_IDLE;
        data.spec_params = 0;
        data.time_out = 1500;
        data.sound_type = MonsterSound::eMonsterSoundEat;
        data.sound_delay = object->db().m_dwEatSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateEat_WalkAway)
    {
        SStateHideFromPoint data;

        data.point = object->CorpseMan.get_corpse_position();
        data.action.action = ACT_WALK_FWD;
        data.distance = 15.f;
        data.accelerated = true;
        data.braking = true;
        data.accel_type = eAT_Calm;
        data.cover_min_dist = 20.f;
        data.cover_max_dist = 30.f;
        data.cover_search_radius = 25.f;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateEat_Rest)
    {
        SStateDataAction data;
        data.action = ACT_REST;
        data.spec_params = 0;
        data.time_out = 8500;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStateEat_CorpseApproachWalk)
    {
        Fvector nearest_bone_pos;
        const CEntityAlive* corpse = object->CorpseMan.get_corpse();
        if (corpse->m_pPhysicsShell == nullptr || !corpse->m_pPhysicsShell->isActive())
        {
            nearest_bone_pos = corpse->Position();
        }
        else
            nearest_bone_pos = object->character_physics_support()->movement()->PHCaptureGetNearestElemPos(corpse);

        SStateDataMoveToPoint data;
        data.point = nearest_bone_pos;
        data.vertex = u32(-1);
        data.action.action = ACT_WALK_FWD;
        data.accelerated = true;
        data.braking = true;
        data.accel_type = eAT_Calm;
        data.completion_dist = object->db().m_fDistToCorpse;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);
        return;
    }
}

bool CStateMonsterEat::check_completion()
{
    if (!corpse || corpse != object->CorpseMan.get_corpse())
        return true;
    if (!hungry())
        return true;

    return false;
}

bool CStateMonsterEat::check_start_conditions()
{
    return (object->CorpseMan.get_corpse() && object->Home->at_home(object->CorpseMan.get_corpse()->Position()) &&
        hungry() && !monster_squad().get_squad(object)->is_corpse_held(object->CorpseMan.get_corpse()));
}

bool CStateMonsterEat::hungry()
{
    return ((m_time_last_eat == 0) || (m_time_last_eat + TIME_NOT_HUNGRY < time()));
}
