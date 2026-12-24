#pragma once
#include "ai/monsters/state.h"
#include "state_data.h"

class CStateMonsterHideFromPoint : public CState
{
    using inherited = CState;

    SStateHideFromPoint data;

public:
    using inherited::inherited;
    void configure(const StateParams& params) override { data = std::get<SStateHideFromPoint>(params); }
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
