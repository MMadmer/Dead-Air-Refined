#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterSquadRest : public CState<_Object>
{
    static constexpr u32 MIN_TIME_IDLE = 5000;
    static constexpr u32 MAX_TIME_IDLE = 10000;

    static constexpr float LEADER_RADIUS = 20.f;
    static constexpr u32 FIND_POINT_ATTEMPTS = 5;

protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    u32 time_next_state_reselect;

public:
    CStateMonsterSquadRest(_Object* obj);
    ~CStateMonsterSquadRest() override;

    void reselect_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_squad_rest_inline.h"
