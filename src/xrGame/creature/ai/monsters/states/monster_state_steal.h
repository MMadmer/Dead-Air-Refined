#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterSteal : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;

private:
    bool check_conditions();
};
