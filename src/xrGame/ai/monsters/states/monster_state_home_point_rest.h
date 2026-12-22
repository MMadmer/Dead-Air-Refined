#pragma once

#include "ai/monsters/states/monster_state_move.h"

template <typename _Object>
class CStateMonsterRestMoveToHomePoint : public CMonsterStateMove<_Object>
{
protected:
    using inherited = CMonsterStateMove<_Object>;
    using state_ptr = CMonsterStateMove<_Object>*;

    u32 m_target_node;

public:
    CStateMonsterRestMoveToHomePoint(_Object* obj) : inherited(obj), m_target_node(0) {}
    void initialize() override;
    void execute() override;
    bool check_start_conditions() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_home_point_rest_inline.h"
