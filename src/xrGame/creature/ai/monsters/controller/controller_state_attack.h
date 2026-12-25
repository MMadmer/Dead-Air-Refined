#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateControllerAttack : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void execute() override;
    bool check_home_point();
};
