#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

// Keeps by the one that has taken it (parts/mind_control.h).
class CStateMonsterControlled : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void reselect_state() override;
    void setup_substates() override;
};
