// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/states/monster_state_rest_round.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "base/ai_space.h"
#include "object/GameObject.h"

namespace
{
constexpr float least_walk = 90.f; // s
constexpr float slowest = 0.6f; // m/s along the straight line: a slow walk by a way twice as long
constexpr float arrives_within = 1.5f, is_there_within = 4.f; // m

struct Stay
{
    EAction action;
    s32 least, greatest; // ms
};

// Nothing in the game is called drinking: where a species has a motion to eat, it holds the head down.
constexpr Stay stay_at(const HomePlace kind)
{
    switch (kind)
    {
    case HomePlace::Water: return {ACT_EAT, 15000, 40000};
    case HomePlace::Carrion: return {ACT_LOOK_AROUND, 10000, 20000};
    default: return {ACT_REST, 90000, 240000};
    }
}
} // namespace

std::span<const StateNode> CStateMonsterRestRound::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRestAt<HomePlace::Den>>(eStateRest_Den),
        state_node<CStateMonsterRestAt<HomePlace::Water>>(eStateRest_Water),
        state_node<CStateMonsterRestAt<HomePlace::Carrion>>(eStateRest_Carrion),
        state_node<CStateMonsterRestAt<HomePlace::Shelter>>(eStateRest_Shelter),
    };
    return nodes;
}

std::span<const Skills::Row> CStateMonsterRestRound::rows() const { return object->Brain->kind().round; }

bool CStateMonsterRestRound::check_start_conditions()
{
    if (!object->Home->may_have_round())
        return false;
    // The others of a squad follow the leader as he rests and walks.
    const CMonsterSquad* const squad = monster_squad().get_squad(object);
    if (squad && squad->SquadActive() && squad->GetLeader() != object)
        return false;
    return m_choice.choose(*this, u32(-1), Device.dwTimeGlobal);
}

bool CStateMonsterRestRound::check_completion()
{
    return !object->Home->may_have_round() || !m_choice.choose(*this, prev_substate, Device.dwTimeGlobal);
}

std::span<const StateNode> CStateMonsterRestAtPlace::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPointEx>(eStateRest_Place_Go),
        state_node<CStateMonsterLookToPoint>(eStateRest_Place_Stay),
    };
    return nodes;
}

bool CStateMonsterRestAtPlace::check_start_conditions()
{
    const std::optional<CMonsterHome::Spot> found = object->Home->find_place(m_kind);
    if (found)
        m_spot = *found;
    return found.has_value();
}

void CStateMonsterRestAtPlace::initialize()
{
    inherited::initialize();
    m_over = false;
    const float metres = ai().level_graph().vertex_position(m_spot.node).distance_to_xz(object->Position());
    m_longest_walk = TTime(std::max(metres / slowest, least_walk) * 1000.f);
}

bool CStateMonsterRestAtPlace::is_there() const
{
    return ai().level_graph().vertex_position(m_spot.node).distance_to_xz(object->Position()) < is_there_within;
}

void CStateMonsterRestAtPlace::execute()
{
    inherited::execute();

    if (current_substate == u32(-1) && prev_substate == eStateRest_Place_Stay)
    {
        m_over = true;
        return;
    }
    const bool stopped_short = current_substate == u32(-1) && !is_there();
    const bool walks_too_long =
        current_substate == eStateRest_Place_Go && time_started() + m_longest_walk < Device.dwTimeGlobal;
    if (!stopped_short && !walks_too_long)
        return;
    // There is no way there, or none worth it.
    object->Home->strike_off(m_spot.node);
    m_over = true;
}

void CStateMonsterRestAtPlace::reselect_state()
{
    select_state(prev_substate == eStateRest_Place_Go ? eStateRest_Place_Stay : eStateRest_Place_Go);
}

void CStateMonsterRestAtPlace::setup_substates()
{
    CState* const state = get_state_current();

    if (current_substate == eStateRest_Place_Go)
    {
        SStateDataMoveToPointEx data;
        data.vertex = m_spot.node;
        data.point = ai().level_graph().vertex_position(m_spot.node);
        data.completion_dist = arrives_within;
        data.time_to_rebuild = u32(-1);
        data.accelerated = true;
        data.braking = true;
        data.accel_type = eAT_Calm;
        data.action.action = ACT_WALK_FWD;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
        state->configure(data);
        return;
    }

    const Stay stay = stay_at(m_kind);
    SStateDataLookToPoint data;
    data.point = m_spot.face;
    data.action.action = stay.action;
    data.action.time_out = u32(Random.randI(stay.least, stay.greatest));
    if (stay.action == ACT_REST)
    {
        Fvector open;
        object->CoverMan->less_cover_direction(open);
        data.point.mad(object->Position(), open, 10.f);
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;
    }
    state->configure(data);
}
