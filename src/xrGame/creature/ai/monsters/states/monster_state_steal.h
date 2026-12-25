#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterSteal : public CState
{
    using inherited = CState;

    static constexpr float STEAL_MIN_DISTANCE = 4.f;
    static constexpr float STEAL_MAX_DISTANCE = 15.f;
    static constexpr float STEAL_MAX_PATH_ANGLE = PI_DIV_6;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;

private:
    bool check_conditions();
};
