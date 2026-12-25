#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_controlled.h"
#include "creature/ai/monsters/controlled_entity.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"

std::span<const StateNode> CStateMonsterControlled::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterCustomAction>(eStateControlled_Follow_Wait),
        state_node<CStateMonsterMoveToPointEx>(eStateControlled_Follow_WalkToObject),
    };
    return nodes;
}

void CStateMonsterControlled::reselect_state()
{
    const float dist = object->Position().distance_to(object->m_controlled->master().Position());
    select_state(dist < Random.randF(STOP_DISTANCE, STAY_DISTANCE) ? eStateControlled_Follow_Wait :
                                                                     eStateControlled_Follow_WalkToObject);
}

void CStateMonsterControlled::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateControlled_Follow_Wait)
    {
        SStateDataAction data;
        data.action = ACT_REST;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;
        data.time_out = Random.randI(MIN_TIME_OUT, MAX_TIME_OUT);

        state->configure(data);

        return;
    }

    if (current_substate == eStateControlled_Follow_WalkToObject)
    {
        SStateDataMoveToPointEx data;

        Fvector dest_pos = random_position(object->m_controlled->master().Position(), 10.f);
        if (!object->control().path_builder().restrictions().accessible(dest_pos))
        {
            data.vertex = object->control().path_builder().restrictions().accessible_nearest(dest_pos, data.point);
        }
        else
        {
            data.point = dest_pos;
            data.vertex = u32(-1);
        }

        data.action.action = ACT_WALK_FWD;
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Calm;
        data.completion_dist = STOP_DISTANCE;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        data.time_to_rebuild = u32(-1);

        state->configure(data);

        return;
    }
}
