#pragma once

#include "ai/monsters/state.h"

class CStateMonsterSquadRest : public CState
{
protected:
    using inherited = CState;

    static constexpr u32 MIN_TIME_IDLE = 5000;
    static constexpr u32 MAX_TIME_IDLE = 10000;

    static constexpr float LEADER_RADIUS = 20.f;
    static constexpr u32 FIND_POINT_ATTEMPTS = 5;

protected:
    u32 time_next_state_reselect{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void reselect_state() override;
    void setup_substates() override;
};
