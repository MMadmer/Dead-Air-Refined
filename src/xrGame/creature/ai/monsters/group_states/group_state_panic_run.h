#pragma once
#include "creature/ai/monsters/dog/dog_state.h"

class CStateGroupPanicRun : public CDogState
{
    using inherited = CDogState;

    static constexpr u32 MIN_UNSEEN_TIME = 15000;
    static constexpr float MIN_DIST_TO_ENEMY = 15.f;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;

    bool check_completion() override;
};
