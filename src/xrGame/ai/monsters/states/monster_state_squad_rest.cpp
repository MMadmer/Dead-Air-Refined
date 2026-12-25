#include "StdAfx.h"
#include "ai/monsters/states/monster_state_squad_rest.h"
#include "ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "state_custom_action.h"
#include "state_move_to_point.h"
#include "restricted_object.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/ai_monster_shared_data.h"
#include "ai/monsters/ai_monster_squad.h"
#include "ai/monsters/ai_monster_squad_manager.h"
#include "ai/monsters/ai_monster_utils.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/control_path_builder.h"
#include "ai/monsters/monster_sound_defs.h"
#include "ai/monsters/state_defs.h"
#include "ai/monsters/state_tree.h"
#include "ai/monsters/states/state_data.h"
#include "GameObject.h"
#include "movement_manager.h"
#include "xrEngine/Feel_Touch.h"

std::span<const StateNode> CStateMonsterSquadRest::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterCustomAction>(eStateSquad_Rest_Idle),
        state_node<CStateMonsterMoveToPoint>(eStateSquad_Rest_WalkAroundLeader),
    };
    return nodes;
}

void CStateMonsterSquadRest::reselect_state()
{
    select_state(Random.randI(2) ? eStateSquad_Rest_Idle : eStateSquad_Rest_WalkAroundLeader);
}

void CStateMonsterSquadRest::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateSquad_Rest_Idle)
    {
        SStateDataAction data;
        data.action = ACT_REST;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;
        data.time_out = Random.randI(MIN_TIME_IDLE, MAX_TIME_IDLE);

        state->configure(data);

        return;
    }

    if (current_substate == eStateSquad_Rest_WalkAroundLeader)
    {
        SStateDataMoveToPoint data;
        CMonsterSquad* squad = monster_squad().get_squad(object);

        if (object->control().path_builder().get_node_in_radius(squad->GetLeader()->ai_location().level_vertex_id(),
                8.f, LEADER_RADIUS, FIND_POINT_ATTEMPTS, data.vertex))
        {
            data.point = ai().level_graph().vertex_position(data.vertex);
        }
        else
        {
            Fvector dest_pos = random_position(squad->GetLeader()->Position(), LEADER_RADIUS);
            if (!object->control().path_builder().restrictions().accessible(dest_pos))
            {
                data.vertex = object->control().path_builder().restrictions().accessible_nearest(dest_pos, data.point);
            }
            else
            {
                data.point = dest_pos;
                data.vertex = u32(-1);
            }
        }

        data.action.action = ACT_WALK_FWD;
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Calm;
        data.completion_dist = 2.f;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }
}
