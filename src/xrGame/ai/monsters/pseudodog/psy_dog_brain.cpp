#include "StdAfx.h"
#include "psy_dog_brain.h"
#include "psy_dog_state_psy_attack.h"

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/parts/phantoms.h"
#include "ai/monsters/states/monster_state_attack.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_hear_danger_sound.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/monster_state_hitted.h"
#include "ai/monsters/states/monster_state_panic.h"
#include "ai/monsters/states/monster_state_rest.h"
#include "ai/monsters/skills.h"
#include "ai/monsters/state_defs.h"
#include "ai/monsters/state_tree.h"

static std::span<const StateNode> psy_dog_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateMonsterAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
        state_node<CStatePsyDogPsyAttack>(eStateAttack_Psy),
    };
    return nodes;
}

static const BrainKind psy_dog_kind{"psy_dog", psy_dog_states, BrainRows::psy_dog};

CPsyDogBrain::CPsyDogBrain(CBaseMonster* monster, const Phantoms& phantoms)
    : inherited(monster, psy_dog_kind), m_phantoms(phantoms)
{
}

bool CPsyDogBrain::holds(const Skills::Condition& condition)
{
    return condition.word == Skills::Word::hides ? m_phantoms.too_few() : inherited::holds(condition);
}
