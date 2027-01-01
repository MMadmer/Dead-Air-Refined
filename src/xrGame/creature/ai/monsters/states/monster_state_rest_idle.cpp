#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_rest_idle.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/cover_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_rest.h"
#include "creature/ai/monsters/states/monster_ways.h"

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
    const CCoverPoint* point = object->CoverMan->find_cover(
        object->Position(), g_monster_rest->close_cover.x, g_monster_rest->close_cover.y);
    if (!point)
    {
        point = object->CoverMan->find_cover(
            object->Position(), g_monster_ways->hides.x, g_monster_ways->hides.y);
        if (!point)
            return;
    }

    m_target_node = point->level_vertex_id();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->hold_cover(object, m_target_node);
}

void CStateMonsterRestIdle::finalize()
{
    inherited::finalize();
    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

void CStateMonsterRestIdle::critical_finalize()
{
    inherited::critical_finalize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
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

        data.point.mad(object->Position(), dir, g_monster_ways->looks_ahead);
        data.action.action = ACT_STAND_IDLE;
        data.action.time_out = g_monster_rest->looks_out;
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
