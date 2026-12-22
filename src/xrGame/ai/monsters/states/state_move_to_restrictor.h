#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterMoveToRestrictor : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterMoveToRestrictor(_Object* obj) : inherited(obj) {}
    ~CStateMonsterMoveToRestrictor() override {}
    void initialize() override;
    void execute() override;

    bool check_start_conditions() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "state_move_to_restrictor_inline.h"
