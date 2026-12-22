#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterControlled : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterControlled(_Object* obj);
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_controlled_inline.h"
