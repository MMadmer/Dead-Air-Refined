#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterRestFun : public CState
{
    using inherited = CState;

private:
    u32 time_last_hit{};

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;
};
