#pragma once

#include "creature/ai/monsters/dog/dog_state.h"

struct StateNode;

class CStateGroupPanic : public CDogState
{
    using inherited = CDogState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void reselect_state() override;
    void check_force_state() override;
    void setup_substates() override;
};
