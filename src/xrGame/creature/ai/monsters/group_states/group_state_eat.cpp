#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_eat.h"
#include "creature/ai/monsters/states/state_data.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/PHMovementControl.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/ai/monsters/group_states/group_state_eat_drag.h"
#include "creature/ai/monsters/group_states/group_state_custom.h"
#include "creature/ai/monsters/group_states/group_state_eat_eat.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"

std::span<const StateNode> CStateGroupEat::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPoint>(eStateEat_CorpseApproachRun),
        state_node<CStateMonsterMoveToPoint>(eStateEat_CorpseApproachWalk),
        state_node<CStateMonsterCustomAction>(eStateEat_CheckCorpse),
        state_node<CStateGroupEating>(eStateEat_Eat),
        state_node<CStateMonsterHideFromPoint>(eStateEat_WalkAway),
        state_node<CStateMonsterCustomAction>(eStateEat_Rest),
        state_node<CStateGroupDrag>(eStateEat_Drag),
        state_node<CStateCustomGroup>(eStateCustom),
    };
    return nodes;
}

void CStateGroupEat::reinit()
{
    inherited::reinit();

    m_time_last_eat = 0;
}

void CStateGroupEat::initialize()
{
    inherited::initialize();
    corpse = object->EatedCorpse;
}

void CStateGroupEat::finalize()
{
    inherited::finalize();

    if (corpse && corpse == object->EatedCorpse)
    {
        const_cast<CEntityAlive*>(object->EatedCorpse.get())->m_use_timeout = scenes.corpse_use_timeout;
        const_cast<CEntityAlive*>(object->EatedCorpse.get())->set_lock_corpse(false);
    }
    if (object->character_physics_support()->movement()->PHCapture())
        object->character_physics_support()->movement()->PHReleaseObject();
    object->EatedCorpse = nullptr;
    scenes.fed = true;
}

void CStateGroupEat::critical_finalize()
{
    inherited::critical_finalize();
    if (corpse && corpse == object->EatedCorpse && check_completion())
    {
        if (object->character_physics_support()->movement()->PHCapture())
            object->character_physics_support()->movement()->PHReleaseObject();
        const_cast<CEntityAlive*>(object->EatedCorpse.get())->m_use_timeout = scenes.corpse_use_timeout;
        const_cast<CEntityAlive*>(object->EatedCorpse.get())->set_lock_corpse(false);
        object->EatedCorpse = nullptr;
        scenes.fed = true;
    }
    if (object->EnemyMan.get_enemy())
        if (object->character_physics_support()->movement()->PHCapture())
            object->character_physics_support()->movement()->PHReleaseObject();
    object->EatedCorpse = nullptr;
    scenes.fed = true;
}

void CStateGroupEat::reselect_state()
{
    if (scenes.chosen())
    {
        select_state(eStateCustom);
        scenes.take_up();
        m_time_last_eat = time() + TIME_NOT_HUNGRY;
        return;
    }

    if (scenes.state_to_resume == eStateEat_Eat)
    {
        scenes.state_to_resume = u32(-1);
        if (object->character_physics_support()->movement()->PHCapture())
            object->character_physics_support()->movement()->PHReleaseObject();
        select_state(eStateEat_Eat);
        return;
    }

    if (prev_substate == u32(-1))
    {
        select_state(eStateEat_CorpseApproachWalk);
        return;
    }

    if (prev_substate == eStateEat_CorpseApproachWalk)
    {
        if (!get_state(eStateEat_CorpseApproachWalk)->check_completion())
        {
            select_state(eStateEat_CorpseApproachWalk);
            return;
        }
        // Lain: added
        if (object->kind().traits.drags_corpses && object->check_eated_corpse_draggable())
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
        if (!get_state(eStateEat_Drag)->check_completion())
        {
            select_state(eStateEat_Drag);
            return;
        }

        if (get_state(eStateEat_Eat)->check_start_conditions())
        {
            scenes.choose(PackScenes::Eat);
            scenes.state_to_resume = eStateEat_Eat;
            select_state(eStateCustom);
            scenes.take_up();
        }
        else
        {
            select_state(eStateEat_CorpseApproachWalk);
        }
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

    select_state(eStateEat_Rest);
}

void CStateGroupEat::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateEat_CorpseApproachRun)
    {
        Fvector nearest_bone_pos;
        const CEntityAlive* corpse = object->EatedCorpse;
        if (!corpse->m_pPhysicsShell || !corpse->m_pPhysicsShell->isActive())
        {
            nearest_bone_pos = corpse->Position();
        }
        else
            nearest_bone_pos = object->character_physics_support()->movement()->PHCaptureGetNearestElemPos(corpse);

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
        data.time_out = 500;
        data.sound_type = MonsterSound::eMonsterSoundEat;
        data.sound_delay = object->db().m_dwEatSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateEat_WalkAway)
    {
        SStateHideFromPoint data;

        data.point = object->EatedCorpse->Position();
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
        data.action = ACT_STAND_IDLE;
        data.spec_params = 0;
        data.time_out = 500;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateEat_CorpseApproachWalk)
    {
        Fvector nearest_bone_pos;
        const CEntityAlive* corpse = object->EatedCorpse;

#ifdef DEBUG
        if (!corpse)
        {
            debug::text_tree tree;
            object->add_debug_info(tree);
            debug::log_text_tree(tree);
            FATAL("Debug info has been added, plz save log");
        }
#endif //#ifdef DEBUG

        if (!corpse->m_pPhysicsShell || !corpse->m_pPhysicsShell->isActive())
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

bool CStateGroupEat::check_completion()
{
    if (!corpse || corpse != object->EatedCorpse)
        return true;
    if (!hungry())
        return true;

    return false;
}

bool CStateGroupEat::check_start_conditions()
{
    if (object->EatedCorpse)
        return true;
    return (object->CorpseMan.get_corpse() && object->Home->at_home(object->CorpseMan.get_corpse()->Position()) &&
        hungry() && !const_cast<CEntityAlive*>(object->CorpseMan.get_corpse())->is_locked_corpse());
}

bool CStateGroupEat::hungry()
{
    return ((m_time_last_eat == 0) || (m_time_last_eat + TIME_NOT_HUNGRY < time()));
}
