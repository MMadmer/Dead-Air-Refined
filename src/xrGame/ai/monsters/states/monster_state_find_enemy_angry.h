#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterFindEnemyAngry : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterFindEnemyAngry(_Object* obj);
    ~CStateMonsterFindEnemyAngry() override;

    void execute() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_find_enemy_angry_inline.h"
