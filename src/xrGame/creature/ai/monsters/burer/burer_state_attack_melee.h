#pragma once

#include "creature/ai/monsters/states/monster_state_attack.h"

class CStateBurerAttackMelee : public CStateMonsterAttack
{
    using inherited = CStateMonsterAttack;

public:
    using inherited::inherited;
    bool check_start_conditions() override;
    bool check_completion() override;
};
