#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterControlledFollow : public CState<_Object>
{
    static constexpr float STOP_DISTANCE = 2.f;
    static constexpr float STAY_DISTANCE = 5.f * STOP_DISTANCE;

    static constexpr u32 MIN_TIME_OUT = 4000;
    static constexpr u32 MAX_TIME_OUT = 6000;

private:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterControlledFollow(_Object* obj);
    void reselect_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_controlled_follow_inline.h"
