#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateMonsterSquadRestFollow : public CState
{
protected:
    using inherited = CState;

protected:
    Fvector last_point{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void reselect_state() override;
    void setup_substates() override;
};
