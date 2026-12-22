#pragma once

#include "ai/monsters/states/monster_state_move.h"

template <typename _Object>
class CStateMonsterAttackCampStealOut : public CMonsterStateMove<_Object>
{
    using inherited = CMonsterStateMove<_Object>;

public:
    CStateMonsterAttackCampStealOut(_Object* obj);

    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_attack_camp_stealout_inline.h"
