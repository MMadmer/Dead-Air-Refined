#include "StdAfx.h"
#include "zombie.h"
#include "zombie_brain.h"
#include "zombie_state_attack_run.h"

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/states/monster_state_attack.h"
#include "ai/monsters/states/monster_state_attack_camp.h"
#include "ai/monsters/states/monster_state_attack_melee.h"
#include "ai/monsters/states/monster_state_attack_on_run.h"
#include "ai/monsters/states/monster_state_attack_run_attack.h"
#include "ai/monsters/states/monster_state_controlled.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_find_enemy.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/monster_state_home_point_attack.h"
#include "ai/monsters/states/monster_state_rest.h"
#include "ai/monsters/states/monster_state_steal.h"
#include "ai/monsters/states/state_hide_from_point.h"

static std::span<const StateNode> zombie_attack_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateZombieAttackRun>(eStateAttack_Run),
        state_node<CStateMonsterAttackMelee>(eStateAttack_Melee),
        state_node<CStateMonsterAttackRunAttack>(eStateAttack_RunAttack),
        state_node<CStateMonsterAttackOnRun>(eStateAttack_Attack_On_Run),
        state_node<CStateMonsterHideFromPoint>(eStateAttack_RunAway),
        state_node<CStateMonsterFindEnemy>(eStateAttack_FindEnemy),
        state_node<CStateMonsterSteal>(eStateAttack_Steal),
        state_node<CStateMonsterAttackCamp>(eStateAttackCamp),
        state_node<CStateMonsterAttackMoveToHomePoint>(eStateAttack_MoveToHomePoint),
    };
    return nodes;
}

static std::span<const StateNode> zombie_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterAttack>(eStateAttack, zombie_attack_states),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterControlled>(eStateControlled),
    };
    return nodes;
}

static const BrainKind zombie_kind{"zombie", zombie_states, BrainRows::zombie};

CZombieBrain::CZombieBrain(CZombie* monster) : inherited(monster, zombie_kind), object(monster) {}

bool CZombieBrain::holds(const Skills::Condition& condition)
{
    return condition.word == Skills::Word::busy ? object->com_man().ta_is_active() : inherited::holds(condition);
}
