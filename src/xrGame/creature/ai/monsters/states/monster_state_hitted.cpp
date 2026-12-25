#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_hitted.h"
#include "creature/ai/monsters/states/monster_state_hitted_hide.h"
#include "creature/ai/monsters/states/monster_state_hitted_moveout.h"
#include "creature/ai/monsters/states/monster_state_home_point_danger.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"

std::span<const StateNode> CStateMonsterHitted::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterHittedHide>(eStateHitted_Hide),
        state_node<CStateMonsterHittedMoveOut>(eStateHitted_MoveOut),
        state_node<CStateMonsterDangerMoveToHomePoint>(eStateHitted_Home),
    };
    return nodes;
}

void CStateMonsterHitted::reselect_state()
{
    if (get_state(eStateHitted_Home)->check_start_conditions())
    {
        select_state(eStateHitted_Home);
        return;
    }

    if (prev_substate == u32(-1))
    {
        select_state(eStateHitted_Hide);
        return;
    }

    if (prev_substate == eStateHitted_Hide)
    {
        select_state(eStateHitted_MoveOut);
        return;
    }

    select_state(eStateHitted_Hide);
}
