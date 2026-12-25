#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateMonsterSquadRest : public CState
{
protected:
    using inherited = CState;

    static constexpr u32 MIN_TIME_IDLE = 5000;
    static constexpr u32 MAX_TIME_IDLE = 10000;

    static constexpr float LEADER_RADIUS = 20.f;
    static constexpr u32 FIND_POINT_ATTEMPTS = 5;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void reselect_state() override;
    void setup_substates() override;
};
