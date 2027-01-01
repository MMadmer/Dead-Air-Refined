#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_home_point_danger.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "xrCore/Tuning.h"

namespace
{
struct HomeHiding
{
    u32 looks_out, looks_around;
    void Read(const Tuning::Section& in)
    {
        in(looks_out, "looks_out");
        in(looks_around, "looks_around");
    }
};
const Tuning::Table<HomeHiding> g_home_hiding{"engine_monster_home_hiding"};
} // namespace

// Construct Substates

std::span<const StateNode> CStateMonsterDangerMoveToHomePoint::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPointEx>(eStatePanic_HomePoint_Hide),
        state_node<CStateMonsterLookToPoint>(eStatePanic_HomePoint_LookOpenPlace),
        state_node<CStateMonsterCustomAction>(eStatePanic_HomePoint_Camp),
    };
    return nodes;
}

// Initialize/Finalize

void CStateMonsterDangerMoveToHomePoint::initialize()
{
    inherited::initialize();

    // get the most danger position
    get_most_danger_pos();

    m_target_node = object->Home->get_place_in_cover();
    m_skip_camp = false;

    if (m_target_node == u32(-1))
    {
        m_target_node = object->Home->get_place();
        m_skip_camp = true;
    }

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->hold_cover(object, m_target_node);
}

void CStateMonsterDangerMoveToHomePoint::finalize()
{
    inherited::finalize();
    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

void CStateMonsterDangerMoveToHomePoint::critical_finalize()
{
    inherited::critical_finalize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

// Check Start Conditions / Completion

bool CStateMonsterDangerMoveToHomePoint::check_start_conditions()
{
    return (!object->Home->at_home() && !object->Home->at_home(get_most_danger_pos()));
}

bool CStateMonsterDangerMoveToHomePoint::check_completion()
{
    if (object->HitMemory.get_last_hit_time() > time_state_started)
        return true;
    if (m_skip_camp && (prev_substate != u32(-1)) && (prev_substate != eStatePanic_HomePoint_Hide))
        return true;

    return false;
}

// Select Substate

void CStateMonsterDangerMoveToHomePoint::reselect_state()
{
    if (prev_substate == u32(-1))
    {
        select_state(eStatePanic_HomePoint_Hide);
        return;
    }

    if (prev_substate == eStatePanic_HomePoint_Hide)
    {
        select_state(eStatePanic_HomePoint_LookOpenPlace);
        return;
    }

    select_state(eStatePanic_HomePoint_Camp);
}

// Setup Substates

void CStateMonsterDangerMoveToHomePoint::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStatePanic_HomePoint_Hide)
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
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStatePanic_HomePoint_LookOpenPlace)
    {
        SStateDataLookToPoint data;

        Fvector dir;
        object->CoverMan->less_cover_direction(dir);

        data.point.mad(object->Position(), dir, g_monster_ways->looks_ahead);
        data.action.action = ACT_STAND_IDLE;
        data.action.time_out = g_home_hiding->looks_out;
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        data.face_delay = 0;

        state->configure(data);
        return;
    }

    if (current_substate == eStatePanic_HomePoint_Camp)
    {
        SStateDataAction data;

        data.action = ACT_LOOK_AROUND;
        data.time_out = g_home_hiding->looks_around;
        data.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }
}
Fvector& CStateMonsterDangerMoveToHomePoint::get_most_danger_pos()
{
    m_danger_pos.set(0, 0, 0);

    if (object->HitMemory.is_hit())
    {
        m_danger_pos = object->HitMemory.get_last_hit_position();
    }
    else if (object->hear_dangerous_sound)
    {
        m_danger_pos = object->SoundMemory.GetSound().position;
    }

    return m_danger_pos;
}
