#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_home_point_attack.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"

// Construct Substates

std::span<const StateNode> CStateGroupAttackMoveToHomePoint::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPointEx>(eStateAttack_HomePoint_Hide),
        state_node<CStateMonsterLookToPoint>(eStateAttack_HomePoint_LookOpenPlace),
    };
    return nodes;
}

// Initialize/Finalize

void CStateGroupAttackMoveToHomePoint::initialize()
{
    inherited::initialize();
    m_target_node = u32(-1);
    m_last_tick_enemy_inaccessible = 0;
    m_first_tick_enemy_inaccessible = 0;
    m_state_started = time();
}

void CStateGroupAttackMoveToHomePoint::finalize()
{
    inherited::finalize();
    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
    m_last_tick_enemy_inaccessible = 0;
    m_first_tick_enemy_inaccessible = 0;
}

void CStateGroupAttackMoveToHomePoint::critical_finalize()
{
    inherited::critical_finalize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
    m_last_tick_enemy_inaccessible = 0;
    m_first_tick_enemy_inaccessible = 0;
}

// Check Start Conditions / Completion

bool CStateGroupAttackMoveToHomePoint::enemy_inaccessible()
{
    Fvector const enemy_pos = object->EnemyMan.known_position();
    Fvector const enemy_vert_pos = ai().level_graph().vertex_position(object->EnemyMan.known_vertex());
    if (enemy_vert_pos.distance_to(enemy_pos) > 1.f)
    {
        return true;
    }
    if (!object->Home->at_home(enemy_pos))
    {
        return true;
    }

    if (!ai().level_graph().valid_vertex_position(enemy_pos))
    {
        return true;
    }

    if (!ai().level_graph().valid_vertex_id(object->EnemyMan.known_vertex()))
    {
        return true;
    }

    return false;
}

bool CStateGroupAttackMoveToHomePoint::check_start_conditions()
{
    if (!object->Home->at_home())
    {
        return true;
    }

    if (enemy_inaccessible())
    {
        if (!m_first_tick_enemy_inaccessible)
        {
            m_first_tick_enemy_inaccessible = xr_current_time();
        }

        m_last_tick_enemy_inaccessible = xr_current_time();

        return xr_current_time() - m_first_tick_enemy_inaccessible > 3000;
    }
    else
    {
        if (m_last_tick_enemy_inaccessible && xr_current_time() - m_last_tick_enemy_inaccessible > 3000)
        {
            m_first_tick_enemy_inaccessible = 0;
            m_last_tick_enemy_inaccessible = 0;
        }
    }

    return false;
}

bool CStateGroupAttackMoveToHomePoint::check_completion()
{
    bool const in_camp_state = prev_substate != u32(-1) && prev_substate != eStateAttack_HomePoint_Hide;

    if (m_skip_camp && in_camp_state)
    {
        return true;
    }

    if (!object->Home->at_home() && !in_camp_state)
    {
        return false;
    }

    if (!enemy_inaccessible() && time() > m_state_started + 5000)
    {
        return true;
    }

    if (object->ai_location().level_vertex_id() == m_target_node &&
        !object->control().path_builder().is_moving_on_path())
    {
        return true;
    }

    return false;
}

// Select Substate

void CStateGroupAttackMoveToHomePoint::reselect_state()
{
    if (prev_substate == eStateAttack_HomePoint_Hide)
    {
        select_state(eStateAttack_HomePoint_LookOpenPlace);
        return;
    }

    select_state(eStateAttack_HomePoint_Hide);
}

// Setup Substates

void CStateGroupAttackMoveToHomePoint::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateAttack_HomePoint_Hide)
    {

        Fvector enemy2home = object->Home->get_home_point();
        enemy2home.sub(object->EnemyMan.known_position());
        enemy2home.normalize_safe();

        m_target_node = object->Home->get_place_in_max_home_to_direction(enemy2home);

        m_skip_camp = false;

        if (m_target_node == u32(-1))
        {
            m_target_node = object->Home->get_place_in_min_home();
            m_skip_camp = true;
        }

        CMonsterSquad* squad = monster_squad().get_squad(object);
        squad->hold_cover(object, m_target_node);

        SStateDataMoveToPointEx data;

        data.vertex = m_target_node;
        data.point = ai().level_graph().vertex_position(data.vertex);
        data.action.action = ACT_RUN;
        data.action.time_out = 0; // do not use time out
        data.completion_dist = 1.f;
        data.time_to_rebuild = 0; // do not rebuild
        data.accelerated = true;
        data.braking = true;
        data.accel_type = eAT_Aggressive;
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStateAttack_HomePoint_LookOpenPlace)
    {
        SStateDataLookToPoint data;

        Fvector dir;
        object->CoverMan->less_cover_direction(dir);

        data.point.mad(object->Position(), dir, 10.f);
        data.action.action = ACT_STAND_IDLE;
        data.action.time_out = 2000;
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        data.face_delay = 0;

        state->configure(data);
        return;
    }
}
