#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_panic.h"
#include "creature/ai/monsters/states/state_data.h"
#include "creature/ai/monsters/states/state_look_unprotected_area.h"
#include "creature/ai/monsters/group_states/group_state_panic_run.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/monster_fear.h"

std::span<const StateNode> CStateGroupPanic::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateGroupPanicRun>(eStatePanic_Run),
        state_node<CStateMonsterLookToUnprotectedArea>(eStatePanic_FaceUnprotectedArea),
        state_node<CStateMonsterAttackMoveToHomePoint>(eStatePanic_MoveToHomePoint),
    };
    return nodes;
}

void CStateGroupPanic::reselect_state()
{
    if (get_state(eStatePanic_MoveToHomePoint)->check_start_conditions())
    {
        select_state(eStatePanic_MoveToHomePoint);
        return;
    }

    if (prev_substate == eStatePanic_Run)
        select_state(eStatePanic_FaceUnprotectedArea);
    else
        select_state(eStatePanic_Run);
}

void CStateGroupPanic::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStatePanic_FaceUnprotectedArea)
    {
        SStateDataAction data;

        data.action = ACT_STAND_IDLE;
        data.spec_params = ASP_STAND_SCARED;
        data.time_out = g_monster_fear->looks_back;
        data.sound_type = MonsterSound::eMonsterSoundPanic;
        data.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }
}

void CStateGroupPanic::check_force_state()
{
    if (current_substate == eStatePanic_FaceUnprotectedArea)
    {
        if (object->EnemyMan.get_enemy_time_last_seen() == Device.dwTimeGlobal)
        {
            select_state(eStatePanic_Run);
            return;
        }
        if (object->HitMemory.get_last_hit_time() + g_monster_fear->hit_lately > Device.dwTimeGlobal)
        {
            select_state(eStatePanic_Run);
            return;
        }
    }
}
