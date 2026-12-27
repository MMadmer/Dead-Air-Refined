#pragma once

#include "creature/ai/monsters/dog/dog_state.h"

struct StateNode;

class CStateGroupRest : public CDogState
{
protected:
    using inherited = CDogState;

    u32 time_for_life{};
    u32 time_for_sleep{};

    // Whether it goes on with the round of its day or begins it.
    bool goes_round();

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
};
