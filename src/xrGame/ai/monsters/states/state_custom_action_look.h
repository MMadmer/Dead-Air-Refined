#pragma once
#include "ai/monsters/state.h"
#include "state_data.h"

class CStateMonsterCustomActionLook : public CState
{
    using inherited = CState;

    SStateDataActionLook data;

public:
    using inherited::inherited;

    void configure(const StateParams& params) override { data = std::get<SStateDataActionLook>(params); }

    void execute() override;
    bool check_completion() override;
};
