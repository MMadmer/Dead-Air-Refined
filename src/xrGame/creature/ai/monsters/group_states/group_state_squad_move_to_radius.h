#pragma once
#include "creature/ai/monsters/dog/dog_state.h"
#include "creature/ai/monsters/states/state_data.h"

class CStateGroupSquadMoveToRadiusEx : public CDogState
{
    using inherited = CDogState;

protected:
    SStateDataMoveToPointEx data;

public:
    using inherited::inherited;
    void configure(const StateParams& params) override { data = std::get<SStateDataMoveToPointEx>(params); }
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};

class CStateGroupSquadMoveToRadius : public CDogState
{
    using inherited = CDogState;

protected:
    SStateDataMoveToPointEx data;

public:
    using inherited::inherited;
    void configure(const StateParams& params) override { data = std::get<SStateDataMoveToPointEx>(params); }
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
