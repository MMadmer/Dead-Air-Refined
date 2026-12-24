#pragma once

#include "ai/monsters/dog/dog_state.h"
#include "EntityCondition.h"
#include "ai/monsters/states/state_data.h"
class CStateGroupRest : public CDogState
{
protected:
    using inherited = CDogState;

    u32 time_for_life{};
    u32 time_for_sleep{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
};
