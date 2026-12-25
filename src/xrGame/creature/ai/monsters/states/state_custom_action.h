#pragma once
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/states/state_data.h"

class CStateMonsterCustomAction : public CState
{
    using inherited = CState;

    SStateDataAction data;

public:
    using inherited::inherited;

    void configure(const StateParams& params) override { data = std::get<SStateDataAction>(params); }

    void execute() override;
    bool check_completion() override;
};
