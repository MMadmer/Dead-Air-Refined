#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_rest_idle.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/cover_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "xrCore/Tuning.h"

namespace
{
struct PackRest
{
    float far_away;
    u32 looks_out;
    void Read(const Tuning::Section& in)
    {
        in(far_away, "far_away");
        in(looks_out, "looks_out");
    }
};
const Tuning::Table<PackRest> g_pack_rest{"engine_pack_rest"};
} // namespace

std::span<const StateNode> CStateGroupRestIdle::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPointEx>(eStateRest_WalkToCover),
        state_node<CStateMonsterLookToPoint>(eStateRest_LookOpenPlace),
        state_node<CStateMonsterMoveToPointEx>(eStateRest_WalkGraphPoint),
        state_node<CStateMonsterCustomAction>(eStateCustom),
    };
    return nodes;
}

void CStateGroupRestIdle::initialize()
{
    inherited::initialize();

    m_target_node = u32(-1);

    if (scenes.fed)
    {
        m_target_node = object->Home->get_place_in_min_home();

        if (m_target_node == u32(-1))
        {
            const CCoverPoint* point = object->CoverMan->find_cover(
                object->Home->get_home_point(), g_monster_ways->home_cover_from, object->Home->get_min_radius());
            if (!point)
                return;
            m_target_node = point->level_vertex_id();
        }
    }
    else
    {
        m_target_node = object->Home->get_place_in_mid_home();

        if (m_target_node == u32(-1))
        {
            const CCoverPoint* point = object->CoverMan->find_cover(
                object->Home->get_home_point(), g_monster_ways->home_cover_from, object->Home->get_mid_radius());
            if (!point)
                return;
            m_target_node = point->level_vertex_id();
        }
    }

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->hold_cover(object, m_target_node);
}

void CStateGroupRestIdle::finalize()
{
    inherited::finalize();
    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

void CStateGroupRestIdle::critical_finalize()
{
    inherited::critical_finalize();

    CMonsterSquad* squad = monster_squad().get_squad(object);
    squad->leave_cover(object);
}

void CStateGroupRestIdle::reselect_state()
{
    if (scenes.state_to_resume == eStateRest_LookOpenPlace)
    {
        scenes.state_to_resume = u32(-1);
        select_state(eStateRest_WalkGraphPoint);
        return;
    }

    if ((prev_substate == u32(-1) && m_target_node != u32(-1)) || (prev_substate == eStateRest_WalkGraphPoint))
    {
        select_state(eStateRest_WalkToCover);
        return;
    }

    if ((prev_substate == eStateRest_WalkToCover) || (prev_substate == u32(-1)))
    {
        scenes.state_to_resume = eStateRest_LookOpenPlace;
        if (scenes.fed)
        {
            scenes.choose(PackScenes::SitDown);
            scenes.fed = false;
        }
        else
        {
            scenes.choose(scenes.any());
        }
        select_state(eStateCustom);
        return;
    }

    select_state(eStateRest_WalkGraphPoint);
}

void CStateGroupRestIdle::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateRest_WalkGraphPoint)
    {
        SStateDataMoveToPointEx data;
        data.vertex = object->Home->get_place_in_mid_home();
        if (data.vertex == u32(-1))
        {
            data.vertex = object->ai_location().level_vertex_id();
        }
        data.point = ai().level_graph().vertex_position(data.vertex);
        const bool far_away = object->Position().distance_to(data.point) > g_pack_rest->far_away;
        data.action.action = scenes.walks_on(far_away) ? ACT_WALK_FWD : ACT_HOME_WALK_SMELLING;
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

    if (current_substate == eStateRest_WalkToCover)
    {
        SStateDataMoveToPointEx data;
        data.vertex = m_target_node;
        if (data.vertex == u32(-1))
        {
            data.vertex = object->ai_location().level_vertex_id();
        }
        data.point = ai().level_graph().vertex_position(data.vertex);
        const bool far_away = object->Position().distance_to(data.point) > g_pack_rest->far_away;
        data.action.action = scenes.walks_on(far_away) ? ACT_WALK_FWD : ACT_HOME_WALK_SMELLING;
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
        data.action.time_out = g_pack_rest->looks_out;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        data.face_delay = 0;

        state->configure(data);
        return;
    }

    if (current_substate == eStateCustom)
    {
        SStateDataAction data;

        data.action = ACT_STAND_IDLE;
        data.time_out = 0; // do not use time out
        if (scenes.scene() == PackScenes::Growl)
        {
            data.sound_type = MonsterSound::eMonsterSoundThreaten;
        }
        else
        {
            data.sound_type = MonsterSound::eMonsterSoundIdle;
        }
        data.sound_delay = object->db().m_dwIdleSndDelay;
        state->configure(data);

        return;
    }
}
