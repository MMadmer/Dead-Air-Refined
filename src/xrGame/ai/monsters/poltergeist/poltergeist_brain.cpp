#include "StdAfx.h"
#include "poltergeist.h"
#include "poltergeist_brain.h"
#include "poltergeist_state_attack_hidden.h"
#include "poltergeist_state_rest.h"

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_panic.h"

static std::span<const StateNode> poltergeist_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CPoltergeistStateRest>(eStateRest),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStatePoltergeistAttackHidden>(eStateAttack_AttackHidden),
        state_node<CStateMonsterPanic>(eStatePanic),
    };
    return nodes;
}

static const BrainKind poltergeist_kind{"poltergeist", poltergeist_states, BrainRows::poltergeist};

CPoltergeistBrain::CPoltergeistBrain(CPoltergeist* monster) : inherited(monster, poltergeist_kind), object(monster) {}

bool CPoltergeistBrain::holds(const Skills::Condition& condition)
{
    if (condition.word == Skills::Word::engaged)
        return object->EnemyMan.get_enemy() && object->detected_enemy();
    return inherited::holds(condition);
}
