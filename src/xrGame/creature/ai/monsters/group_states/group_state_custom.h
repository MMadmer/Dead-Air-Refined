#pragma once

#include "creature/ai/monsters/dog/dog_state.h"

struct StateNode;

class CStateCustomGroup : public CDogState
{
protected:
    using inherited = CDogState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void execute() override;
    void setup_substates() override;
    bool check_completion() override;
};
