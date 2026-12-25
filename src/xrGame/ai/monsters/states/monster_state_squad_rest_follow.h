#pragma once

#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

struct StateNode;

class CStateMonsterSquadRestFollow : public CState
{
protected:
    using inherited = CState;

    static constexpr float STOP_DISTANCE = 2.f;
    static constexpr float STAY_DISTANCE = 5 * STOP_DISTANCE;

    static constexpr u32 MIN_TIME_OUT = 2000;
    static constexpr u32 MAX_TIME_OUT = 3000;

protected:
    Fvector last_point{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void reselect_state() override;
    void setup_substates() override;
};
