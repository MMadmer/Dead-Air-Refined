#pragma once

#include "ai/monsters/state.h"
#include "ai/monsters/states/monster_state_attack.h"

template <typename _Object>
class CStateBurerAttackMelee : public CStateMonsterAttack<_Object>
{
    using inherited = CStateMonsterAttack<_Object>;

public:
    CStateBurerAttackMelee(_Object* obj);
    bool check_start_conditions() override;
    bool check_completion() override;
};

#include "burer_state_attack_melee_inline.h"
