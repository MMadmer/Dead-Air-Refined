#pragma once
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/states/state_data.h"

class CStateMonsterLookToPoint : public CState
{
    using inherited = CState;

    SStateDataLookToPoint data;

public:
    using inherited::inherited;

    void configure(const StateParams& params) override { data = std::get<SStateDataLookToPoint>(params); }

    void execute() override;
    bool check_completion() override;
};
