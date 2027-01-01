#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterPanicRun : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
