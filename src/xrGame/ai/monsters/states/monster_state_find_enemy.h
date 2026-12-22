#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterFindEnemy : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterFindEnemy(_Object* obj);
    ~CStateMonsterFindEnemy() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    void reselect_state() override;
};

#include "monster_state_find_enemy_inline.h"
