#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterHittedHide : public CState
{
    using inherited = CState;

    static constexpr float GOOD_DISTANCE_IN_COVER = 15.f;
    static constexpr float MIN_HIDE_TIME = 3.f;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_completion() override;
    bool check_start_conditions() override;
};
