#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterAttackRunAttack : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterAttackRunAttack(_Object* obj) : inherited(obj){};

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
    bool check_start_conditions() override;
};

#include "monster_state_attack_run_attack_inline.h"
