#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_find_enemy.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_run.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_angry.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_walk.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_look.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"

std::span<const StateNode> CStateMonsterFindEnemy::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterFindEnemyRun>(eStateFindEnemy_Run),
        state_node<CStateMonsterFindEnemyLook>(eStateFindEnemy_LookAround),
        state_node<CStateMonsterFindEnemyAngry>(eStateFindEnemy_Angry),
        state_node<CStateMonsterFindEnemyWalkAround>(eStateFindEnemy_WalkAround),
    };
    return nodes;
}

void CStateMonsterFindEnemy::reselect_state()
{
    if (prev_substate == u32(-1))
    {
        select_state(eStateFindEnemy_Run);
        return;
    }

    switch (prev_substate)
    {
    case eStateFindEnemy_Run: select_state(eStateFindEnemy_LookAround); break;
    case eStateFindEnemy_LookAround: select_state(eStateFindEnemy_Angry); break;
    case eStateFindEnemy_Angry: select_state(eStateFindEnemy_WalkAround); break;
    case eStateFindEnemy_WalkAround: select_state(eStateFindEnemy_WalkAround); break;
    }
}
