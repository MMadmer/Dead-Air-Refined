#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack_camp.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/states/monster_state_attack_camp_stealout.h"
#include "creature/cover_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_ambush.h"
#include "creature/ai/monsters/states/monster_ways.h"

std::span<const StateNode> CStateMonsterAttackCamp::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPointEx>(eStateAttackCamp_Hide),
        state_node<CStateMonsterLookToPoint>(eStateAttackCamp_Camp),
        state_node<CStateMonsterAttackCampStealOut>(eStateAttackCamp_StealOut),
    };
    return nodes;
}

void CStateMonsterAttackCamp::initialize()
{
    inherited::initialize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->hold_cover(object, m_target_node);
}

void CStateMonsterAttackCamp::finalize()
{
    inherited::finalize();
    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

void CStateMonsterAttackCamp::critical_finalize()
{
    inherited::critical_finalize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

bool CStateMonsterAttackCamp::check_completion()
{
    if (current_substate == eStateAttackCamp_StealOut)
    {
        return get_state_current()->check_completion();
    }

    if (current_substate == eStateAttackCamp_Camp)
    {
        if (object->EnemyMan.see_enemy_now())
            return true;
        if (object->HitMemory.get_last_hit_time() >get_state_current()->time_started())
            return true;
    }

    if (object->EnemyMan.known_position().distance_to(object->Position()) < g_monster_ambush->given_up_within)
        return true;

    return false;
}

bool CStateMonsterAttackCamp::check_start_conditions()
{
    if (!object->kind().traits.lies_in_wait)
        return false;

    // check enemy
    if (!object->EnemyMan.get_enemy())
        return false;

    // check distance to enemy
    if (object->Position().distance_to(object->EnemyMan.get_enemy_position()) < g_monster_ambush->farther_than)
        return false;

    // check if enemy see me
    // if (EnemyMan.get_flags().is(FLAG_ENEMY_DOESNT_SEE_ME)) return false;

    // try to get cover
    const CCoverPoint* point = object->CoverMan->find_cover(
        object->EnemyMan.get_enemy_position(), g_monster_ways->hides.x, g_monster_ways->hides.y);
    if (!point)
        return false;

    m_target_node = point->level_vertex_id();

    return true;
}

void CStateMonsterAttackCamp::reselect_state()
{
    if (prev_substate == u32(-1))
    {
        select_state(eStateAttackCamp_Hide);
        return;
    }

    if (prev_substate == eStateAttackCamp_Hide)
    {
        select_state(eStateAttackCamp_Camp);
        return;
    }

    if (prev_substate == eStateAttackCamp_Camp)
    {
        if (get_state(eStateAttackCamp_StealOut)->check_start_conditions())
            select_state(eStateAttackCamp_StealOut);
        else
            select_state(eStateAttackCamp_Hide);
        return;
    }

    if (prev_substate == eStateAttackCamp_StealOut)
    {
        select_state(eStateAttackCamp_Camp);
        return;
    }
}

void CStateMonsterAttackCamp::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateAttackCamp_Hide)
    {
        SStateDataMoveToPointEx data;

        data.vertex = m_target_node;
        data.point = ai().level_graph().vertex_position(data.vertex);
        data.action.action = ACT_RUN;
        data.action.time_out = 0; // do not use time out
        data.completion_dist = g_monster_ways->comes_within;
        data.time_to_rebuild = 0; // do not rebuild
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStateAttackCamp_Camp)
    {
        SStateDataLookToPoint data;

        Fvector dir;
        object->CoverMan->less_cover_direction(dir);

        data.point.mad(object->Position(), dir, g_monster_ways->looks_ahead);
        data.action.action = ACT_STAND_IDLE;
        data.action.time_out = g_monster_ambush->waits;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        data.face_delay = 0;

        state->configure(data);
        return;
    }
}
