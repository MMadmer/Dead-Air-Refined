#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterPanicRun : public CState
{
    using inherited = CState;

    static constexpr u32 MIN_UNSEEN_TIME = 15000;
    static constexpr float MIN_DIST_TO_ENEMY = 15.f;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
