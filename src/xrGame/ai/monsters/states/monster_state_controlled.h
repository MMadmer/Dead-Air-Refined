#pragma once

#include "ai/monsters/state.h"

class CStateMonsterControlled : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void execute() override;
};
