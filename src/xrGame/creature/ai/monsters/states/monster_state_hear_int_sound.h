#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateMonsterHearInterestingSound : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void reselect_state() override;
    void setup_substates() override;

private:
    Fvector get_target_position();
};
