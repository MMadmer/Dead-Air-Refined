#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateCaptureJumpBloodsucker : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void execute() override;
    void setup_substates() override;
};
