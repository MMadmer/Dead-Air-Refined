// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/state.h"
#include "ai/monsters/state_monster.h"

#include <algorithm>
#include <atomic>

namespace
{
struct StateName
{
    EMonsterState state;
    pcstr name;
};

// The words a config names a state by: never renamed.
constexpr StateName names_of_states[] = {
    {eStateRest, "Rest"},
    {eStateRest_WalkGraphPoint, "Rest_WalkGraphPoint"},
    {eStateRest_Idle, "Rest_Idle"},
    {eStateRest_Fun, "Rest_Fun"},
    {eStateRest_Sleep, "Rest_Sleep"},
    {eStateRest_MoveToHomePoint, "Rest_MoveToHomePoint"},
    {eStateRest_WalkToCover, "Rest_WalkToCover"},
    {eStateRest_LookOpenPlace, "Rest_LookOpenPlace"},
    {eStateEat, "Eat"},
    {eStateEat_CorpseApproachRun, "Eat_CorpseApproachRun"},
    {eStateEat_CorpseApproachWalk, "Eat_CorpseApproachWalk"},
    {eStateEat_CheckCorpse, "Eat_CheckCorpse"},
    {eStateEat_Eat, "Eat_Eat"},
    {eStateEat_WalkAway, "Eat_WalkAway"},
    {eStateEat_Rest, "Eat_Rest"},
    {eStateEat_Drag, "Eat_Drag"},
    {eStateAttack, "Attack"},
    {eStateAttack_Run, "Attack_Run"},
    {eStateAttack_Melee, "Attack_Melee"},
    {eStateAttack_RunAttack, "Attack_RunAttack"},
    {eStateAttack_RunAway, "Attack_RunAway"},
    {eStateAttack_FindEnemy, "Attack_FindEnemy"},
    {eStateAttack_Steal, "Attack_Steal"},
    {eStateAttack_AttackHidden, "Attack_AttackHidden"},
    {eStateAttack_Hide, "Attack_Hide"},
    {eStateAttack_HideInCover, "Attack_HideInCover"},
    {eStateAttack_MoveOut, "Attack_MoveOut"},
    {eStateAttack_CampInCover, "Attack_CampInCover"},
    {eStateAttack_ControlFire, "Attack_ControlFire"},
    {eStateAttack_ControlTube, "Attack_ControlTube"},
    {eStateAttack_HideInCoverLite, "Attack_HideInCoverLite"},
    {eStateAttackCamp, "AttackCamp"},
    {eStateAttackCamp_Hide, "AttackCamp_Hide"},
    {eStateAttackCamp_Camp, "AttackCamp_Camp"},
    {eStateAttackCamp_StealOut, "AttackCamp_StealOut"},
    {eStateAttack_Psy, "Attack_Psy"},
    {eStateAttack_Attack_On_Run, "Attack_OnTheRun"},
    {eStateAttack_MoveToHomePoint, "Attack_MoveToHomePoint"},
    {eStateAttack_HomePoint_Hide, "Attack_HomePoint_Hide"},
    {eStateAttack_HomePoint_Camp, "Attack_HomePoint_Camp"},
    {eStateAttack_HomePoint_LookOpenPlace, "Attack_HomePoint_LookOpenPlace"},
    {eStatePanic, "Panic"},
    {eStatePanic_Run, "Panic_Run"},
    {eStatePanic_FaceUnprotectedArea, "Panic_FaceUnprotectedArea"},
    {eStatePanic_MoveToHomePoint, "Panic_MoveToHomePoint"},
    {eStatePanic_HomePoint_Hide, "Panic_HomePoint_Hide"},
    {eStatePanic_HomePoint_LookOpenPlace, "Panic_HomePoint_LookOpenPlace"},
    {eStatePanic_HomePoint_Camp, "Panic_HomePoint_Camp"},
    {eStateHitted, "Hitted"},
    {eStateHitted_Hide, "Hitted_Hide"},
    {eStateHitted_MoveOut, "Hitted_MoveOut"},
    {eStateHitted_Home, "Hitted_Home"},
    {eStateHearDangerousSound, "HearDangerousSound"},
    {eStateHearDangerousSound_Hide, "HearDangerousSound_Hide"},
    {eStateHearDangerousSound_FaceOpenPlace, "HearDangerousSound_FaceOpenPlace"},
    {eStateHearDangerousSound_StandScared, "HearDangerousSound_StandScared"},
    {eStateHearDangerousSound_Home, "HearDangerousSound_Home"},
    {eStateHearInterestingSound, "HearInterestingSound"},
    {eStateHearInterestingSound_MoveToDest, "HearInterestingSound_MoveToDest"},
    {eStateHearInterestingSound_LookAround, "HearInterestingSound_LookAround"},
    {eStateControlled, "Controlled"},
    {eStateControlled_Follow, "Controlled_Follow"},
    {eStateControlled_Attack, "Controlled_Attack"},
    {eStateControlled_Follow_Wait, "Controlled_Follow_Wait"},
    {eStateControlled_Follow_WalkToObject, "Controlled_Follow_WalkToObject"},
    {eStateThreaten, "Threaten"},
    {eStateFindEnemy, "FindEnemy"},
    {eStateFindEnemy_Run, "FindEnemy_Run"},
    {eStateFindEnemy_LookAround, "FindEnemy_LookAround"},
    {eStateFindEnemy_Angry, "FindEnemy_Angry"},
    {eStateFindEnemy_WalkAround, "FindEnemy_WalkAround"},
    {eStateFindEnemy_LookAround_MoveToPoint, "FindEnemy_LookAround_MoveToPoint"},
    {eStateFindEnemy_LookAround_LookAround, "FindEnemy_LookAround_LookAround"},
    {eStateFindEnemy_LookAround_TurnToPoint, "FindEnemy_LookAround_TurnToPoint"},
    {eStateSquad, "Squad"},
    {eStateSquad_Rest, "Squad_Rest"},
    {eStateSquad_RestFollow, "Squad_RestFollow"},
    {eStateSquad_Rest_Idle, "Squad_Rest_Idle"},
    {eStateSquad_Rest_WalkAroundLeader, "Squad_Rest_WalkAroundLeader"},
    {eStateSquad_RestFollow_Idle, "Squad_RestFollow_Idle"},
    {eStateSquad_RestFollow_WalkToPoint, "Squad_RestFollow_WalkToPoint"},
    {eStateCustom, "Custom"},
    {eStateBurerScanning, "BurerScanning"},
    {eStateCustomMoveToRestrictor, "CustomMoveToRestrictor"},
    {eStateSmartTerrainTask, "SmartTerrainTask"},
    {eStateSmartTerrainTaskGamePathWalk, "SmartTerrainTaskGamePathWalk"},
    {eStateSmartTerrainTaskLevelPathWalk, "SmartTerrainTaskLevelPathWalk"},
    {eStateSmartTerrainTaskWaitCapture, "SmartTerrainTaskWaitCapture"},
    {eStateCustom_Vampire, "Custom_Vampire"},
    {eStateVampire_ApproachEnemy, "Vampire_ApproachEnemy"},
    {eStateVampire_Execute, "Vampire_Execute"},
    {eStateVampire_RunAway, "Vampire_RunAway"},
    {eStateVampire_Hide, "Vampire_Hide"},
    {eStateBurerAttack_Tele, "BurerAttack_Tele"},
    {eStateBurerAttack_Gravi, "BurerAttack_Gravi"},
    {eStateBurerAttack_RunAround, "BurerAttack_RunAround"},
    {eStateBurerAttack_FaceEnemy, "BurerAttack_FaceEnemy"},
    {eStateBurerAttack_Melee, "BurerAttack_Melee"},
    {eStateBurerAttack_Shield, "BurerAttack_Shield"},
    {eStateBurerAttack_AntiAim, "BurerAttack_AntiAim"},
    {eStatePredator_MoveToCover, "Predator_MoveToCover"},
    {eStatePredator_LookOpenPlace, "Predator_LookOpenPlace"},
    {eStatePredator_Camp, "Predator_Camp"},
    {eStatePredator, "Predator"},
};
} // namespace

pcstr state_name(u32 state) noexcept
{
    for (const StateName& known : names_of_states)
        if (known.state == state)
            return known.name;
    return "Unknown";
}

u32 state_by_name(std::string_view name) noexcept
{
    for (const StateName& known : names_of_states)
        if (name == known.name)
            return known.state;
    return u32(eStateUnknown);
}

xr_string make_xrstr(EMonsterState state) noexcept { return state_name(state); }

void CState::reinit()
{
    if (CState* current = get_state_current())
        current->critical_finalize();

    for (const StateChild& child : m_children)
        child.state->reinit();

    reset();
}

void CState::read_skills(Skills::Overlay& overlay, xr_vector<Skills::Table>& tables) const
{
    for (const StateChild& child : m_children)
        child.state->read_skills(overlay, tables);
}

void CState::take_skills(std::span<const Skills::Table>& tables)
{
    for (const StateChild& child : m_children)
        child.state->take_skills(tables);
}

void CState::initialize()
{
    time_state_started = Device.dwTimeGlobal;

    // nothing runs below yet: the first update chooses
    current_substate = u32(-1);
    prev_substate = u32(-1);
}

void CState::execute()
{
    VERIFY(object->g_Alive());
    check_force_state();

    if (current_substate == u32(-1))
    {
        reselect_state();

#ifdef DEBUG
        if (current_substate == u32(-1))
        {
            debug::text_tree tree;
            object->add_debug_info(tree);
            debug::log_text_tree(tree);
            VERIFY(current_substate != u32(-1));
        }
#endif
    }

    CState* const state = get_state_current();
    if (!state)
        return;
    state->execute();

    prev_substate = current_substate;

    if (state->check_completion())
    {
        state->finalize();
        current_substate = u32(-1);
    }
}

void CState::finalize() { reset(); }

void CState::critical_finalize()
{
    if (CState* current = get_state_current())
        current->critical_finalize();
    reset();
}

void CState::reset()
{
    current_substate = u32(-1);
    prev_substate = u32(-1);
    time_state_started = 0;
}

void CState::select_state(u32 new_state_id)
{
    if (current_substate == new_state_id)
        return;
    AiTrace::put(AiTrace::Event::State, object->ID(), new_state_id, current_substate);

    if (CState* previous = get_state_current())
        previous->critical_finalize();

    // A state that is not in the tree is refused: nothing runs until the next choice.
    CState* const state = get_state(new_state_id);
    current_substate = state ? new_state_id : u32(-1);
    if (!state)
        return;

    setup_substates();
    state->initialize();
}

CState* CState::find_state(u32 state_id) const
{
    const auto found = std::ranges::find(m_children, state_id, &StateChild::id);
    return found == m_children.end() ? nullptr : found->state;
}

CState* CState::get_state(u32 state_id) const
{
    if (CState* state = find_state(state_id))
        return state;

    static std::atomic<u32> refused{};
    const u32 count = ++refused;
    if (count <= 5 || !(count % 200))
        Msg("! Monster FSM: [%s] has no state [%s] (%x) here - refused (case %u)", object->cNameSect().c_str(),
            state_name(state_id), state_id, count);
    return nullptr;
}

CState* CState::get_state_current() const
{
    return current_substate == u32(-1) ? nullptr : get_state(current_substate);
}

EMonsterState CState::get_state_type() const
{
    const CState* const state = get_state_current();
    if (!state)
        return eStateUnknown;

    const EMonsterState below = state->get_state_type();
    return below == eStateUnknown ? EMonsterState(current_substate) : below;
}

bool CState::check_control_start_conditions(ControlCom::EControlType type)
{
    CState* const state = get_state_current();
    return !state || state->check_control_start_conditions(type);
}

#ifdef DEBUG
void CState::add_debug_info(debug::text_tree& root_s) const
{
    if (m_children.empty())
    {
        root_s.add_line("Current");
        return;
    }
    for (const StateChild& child : m_children)
    {
        debug::text_tree& state_s = root_s.add_line(EMonsterState(child.id));
        if (current_substate == child.id)
            child.state->add_debug_info(state_s);
    }
}
#endif
