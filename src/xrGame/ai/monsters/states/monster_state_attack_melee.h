#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterAttackMelee : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterAttackMelee(_Object* obj);
    ~CStateMonsterAttackMelee() override;

    void execute() override;

    bool check_completion() override;
    bool check_start_conditions() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_attack_melee_inline.h"
