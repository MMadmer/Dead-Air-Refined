#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

// Keeps by the one that has taken it (parts/mind_control.h).
class CStateMonsterControlled : public CState
{
    using inherited = CState;

    static constexpr float STOP_DISTANCE = 2.f;
    static constexpr float STAY_DISTANCE = 5.f * STOP_DISTANCE;

    static constexpr u32 MIN_TIME_OUT = 4000;
    static constexpr u32 MAX_TIME_OUT = 6000;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void reselect_state() override;
    void setup_substates() override;
};
