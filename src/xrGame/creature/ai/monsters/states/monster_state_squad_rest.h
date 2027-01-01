#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateMonsterSquadRest : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void reselect_state() override;
    void setup_substates() override;
};
