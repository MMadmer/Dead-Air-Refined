#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterFindEnemyLook : public CState<_Object>
{
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    bool look_right_side;
    u8 current_stage;
    Fvector target_point;

    Fvector current_dir;
    Fvector start_position;

    enum
    {
        eMoveToPoint = u32(0),
        eLookAround,
        eTurnToPoint
    };

public:
    CStateMonsterFindEnemyLook(_Object* obj);
    ~CStateMonsterFindEnemyLook() override;

    void initialize() override;
    void reselect_state() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    void setup_substates() override;
};

#include "monster_state_find_enemy_look_inline.h"
