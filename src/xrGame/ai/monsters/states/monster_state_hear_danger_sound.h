#pragma once

#include "ai/monsters/state.h"

class CStateMonsterHearDangerousSound : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void reselect_state() override;
    void setup_substates() override;
};
