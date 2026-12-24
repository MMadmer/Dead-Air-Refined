#pragma once

#include "ai/monsters/state.h"
#include "monster_state_attack.h"

class CStateMonsterControlledAttack : public CStateMonsterAttack
{
    using inherited = CStateMonsterAttack;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;

private:
    const CEntityAlive* get_enemy();
};
