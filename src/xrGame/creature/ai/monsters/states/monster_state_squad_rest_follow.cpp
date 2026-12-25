#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_squad_rest_follow.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"

std::span<const StateNode> CStateMonsterSquadRestFollow::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterCustomAction>(eStateSquad_RestFollow_Idle),
        state_node<CStateMonsterMoveToPointEx>(eStateSquad_RestFollow_WalkToPoint),
    };
    return nodes;
}

void CStateMonsterSquadRestFollow::initialize()
{
    inherited::initialize();

    const SSquadCommand& command = monster_squad().get_squad(object)->GetCommand(object);
    last_point = command.position;
}

void CStateMonsterSquadRestFollow::reselect_state()
{
    const SSquadCommand& command = monster_squad().get_squad(object)->GetCommand(object);
    if (command.position.distance_to(object->Position()) < Random.randF(STOP_DISTANCE, STAY_DISTANCE))
    {
        select_state(eStateSquad_RestFollow_Idle);
    }
    else
    {
        select_state(eStateSquad_RestFollow_WalkToPoint);
    }
}

void CStateMonsterSquadRestFollow::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateSquad_RestFollow_Idle)
    {
        SStateDataAction data;
        data.action = ACT_REST;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;
        data.time_out = Random.randI(MIN_TIME_OUT, MAX_TIME_OUT);

        state->configure(data);

        return;
    }

    if (current_substate == eStateSquad_RestFollow_WalkToPoint)
    {
        SStateDataMoveToPointEx data;

        Fvector dest_pos = monster_squad().get_squad(object)->GetCommand(object).position;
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
