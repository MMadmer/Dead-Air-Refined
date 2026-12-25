#include "StdAfx.h"
#include "creature/ai/monsters/pseudodog/psy_dog_state_psy_attack.h"
#include "creature/ai/monsters/pseudodog/psy_dog_state_psy_attack_hide.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"

std::span<const StateNode> CStatePsyDogPsyAttack::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStatePsyDogHide>(eStateAttack_HideInCover),
    };
    return nodes;
}

void CStatePsyDogPsyAttack::reselect_state() { select_state(eStateAttack_HideInCover); }
