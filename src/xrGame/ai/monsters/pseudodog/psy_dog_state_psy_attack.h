#pragma once

#include "ai/monsters/state.h"

class CStatePsyDogPsyAttack : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void reselect_state() override;
};
