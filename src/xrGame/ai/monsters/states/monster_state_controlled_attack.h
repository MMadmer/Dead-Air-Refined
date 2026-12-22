#pragma once

#include "ai/monsters/state.h"
#include "monster_state_attack.h"

template <typename _Object>
class CStateMonsterControlledAttack : public CStateMonsterAttack<_Object>
{
    using inherited = CStateMonsterAttack<_Object>;

public:
    CStateMonsterControlledAttack(_Object* obj);
    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;

private:
    const CEntityAlive* get_enemy();
};

#include "monster_state_controlled_attack_inline.h"
