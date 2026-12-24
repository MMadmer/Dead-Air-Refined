// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/brains.h"
#include "ai/monsters/brain_rows.h"
#include "ai/monsters/chimera/chimera_attack_state.h"
#include "ai/monsters/states/monster_state_attack.h"
#include "ai/monsters/states/monster_state_controlled.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_hear_danger_sound.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/monster_state_hitted.h"
#include "ai/monsters/states/monster_state_panic.h"
#include "ai/monsters/states/monster_state_rest.h"

namespace Brains
{
std::span<const StateNode> controlled_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateMonsterAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
        state_node<CStateMonsterControlled>(eStateControlled),
    };
    return nodes;
}

std::span<const StateNode> common_states()
{
    const std::span<const StateNode> states = controlled_states();
    return states.first(states.size() - 1);
}

namespace
{
std::span<const StateNode> chimera_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<ChimeraAttackState>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
    };
    return nodes;
}
} // namespace

const BrainKind boar{"boar", controlled_states, BrainRows::boar};
const BrainKind cat{"cat", common_states, BrainRows::cat};
const BrainKind chimera{"chimera", chimera_states, BrainRows::chimera};
const BrainKind flesh{"flesh", controlled_states, BrainRows::flesh};
const BrainKind fracture{"fracture", common_states, BrainRows::fracture};
const BrainKind pseudodog{"pseudodog", common_states, BrainRows::pseudodog};
const BrainKind pseudogigant{"pseudogigant", controlled_states, BrainRows::boar};
const BrainKind tushkano{"tushkano", controlled_states, BrainRows::tushkano};
} // namespace Brains
