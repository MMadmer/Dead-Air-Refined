#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterSquadRestFollow : public CState<_Object>
{
    static constexpr float STOP_DISTANCE = 2.f;
    static constexpr float STAY_DISTANCE = 5 * STOP_DISTANCE;

    static constexpr u32 MIN_TIME_OUT = 2000;
    static constexpr u32 MAX_TIME_OUT = 3000;

protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    Fvector last_point;

public:
    CStateMonsterSquadRestFollow(_Object* obj);
    ~CStateMonsterSquadRestFollow() override;

    void initialize() override;
    void reselect_state() override;
    void setup_substates() override;
    void check_force_state() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_squad_rest_follow_inline.h"
