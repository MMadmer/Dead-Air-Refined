#include "StdAfx.h"
#include "ai/monsters/states/monster_state_controlled_follow.h"
#include "ai/monsters/controlled_entity.h"
#include "ai/monsters/state_monster.h"
#include "state_custom_action.h"
#include "state_move_to_point.h"

std::span<const StateNode> CStateMonsterControlledFollow::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterCustomAction>(eStateControlled_Follow_Wait),
        state_node<CStateMonsterMoveToPointEx>(eStateControlled_Follow_WalkToObject),
    };
    return nodes;
}

void CStateMonsterControlledFollow::reselect_state()
{
    const CEntity* target_object = object->m_controlled->get_data().m_object;

    const float dist = object->Position().distance_to(target_object->Position());
    select_state(dist < Random.randF(STOP_DISTANCE, STAY_DISTANCE) ? eStateControlled_Follow_Wait :
                                                                     eStateControlled_Follow_WalkToObject);
}

void CStateMonsterControlledFollow::setup_substates()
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

        const CEntity* target_object = object->m_controlled->get_data().m_object;

        Fvector dest_pos = random_position(target_object->Position(), 10.f);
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
