#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterRestFun : public CState
{
    using inherited = CState;

    static constexpr float IMPULSE_TO_CORPSE = 15.f;
    static constexpr u32 MIN_DELAY = 100;
    static constexpr u32 TIME_IN_STATE = 8000;

private:
    u32 time_last_hit{};

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;
};
