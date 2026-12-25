#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterAttackCampStealOut : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;
};
