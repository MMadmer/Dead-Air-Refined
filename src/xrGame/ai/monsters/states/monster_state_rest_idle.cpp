#include "StdAfx.h"
#include "ai/monsters/states/monster_state_rest_idle.h"
#include "ai/monsters/state_monster.h"
#include "state_move_to_point.h"
#include "state_look_point.h"
#include "state_custom_action.h"
#include "cover_point.h"

std::span<const StateNode> CStateMonsterRestIdle::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPointEx>(eStateRest_WalkToCover),
        state_node<CStateMonsterLookToPoint>(eStateRest_LookOpenPlace),
        state_node<CStateMonsterCustomAction>(eStateRest_Idle),
    };
    return nodes;
}

void CStateMonsterRestIdle::initialize()
{
    inherited::initialize();

    m_target_node = u32(-1);

    // try to get cover
    const CCoverPoint* point = object->CoverMan->find_cover(object->Position(), 5.f, 10.f);
    if (!point)
    {
        point = object->CoverMan->find_cover(object->Position(), 10.f, 30.f);
        if (!point)
            return;
    }

    m_target_node = point->level_vertex_id();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->lock_cover(m_target_node);
}

void CStateMonsterRestIdle::finalize()
{
    inherited::finalize();
    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->unlock_cover(m_target_node);
}

void CStateMonsterRestIdle::critical_finalize()
{
    inherited::critical_finalize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->unlock_cover(m_target_node);
}

void CStateMonsterRestIdle::reselect_state()
{
    if ((prev_substate == u32(-1)) && (m_target_node != u32(-1)))
    {
        select_state(eStateRest_WalkToCover);
        return;
    }

    if ((prev_substate == eStateRest_WalkToCover) || (prev_substate == u32(-1)))
    {
        select_state(eStateRest_LookOpenPlace);
        return;
    }

    select_state(eStateRest_Idle);
}

void CStateMonsterRestIdle::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateRest_WalkToCover)
    {
        SStateDataMoveToPointEx data;

        data.vertex = m_target_node;
        data.point = ai().level_graph().vertex_position(data.vertex);
        data.action.action = ACT_WALK_FWD;
        data.action.time_out = 0; // do not use time out
        data.completion_dist = 0.f; // get exactly to the point
        data.time_to_rebuild = 0; // do not rebuild
        data.accelerated = true;
        data.braking = true;
        data.accel_type = eAT_Calm;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStateRest_LookOpenPlace)
    {
        SStateDataLookToPoint data;

        Fvector dir;
        object->CoverMan->less_cover_direction(dir);

        data.point.mad(object->Position(), dir, 10.f);
        data.action.action = ACT_STAND_IDLE;
        data.action.time_out = 2000;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        data.face_delay = 0;

        state->configure(data);
        return;
    }

    if (current_substate == eStateRest_Idle)
    {
        SStateDataAction data;

        data.action = ACT_REST;
        data.time_out = 0; // do not use time out
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }
}
