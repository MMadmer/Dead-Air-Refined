#pragma once
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/states/state_data.h"

class CStateMonsterMoveToPoint : public CState
{
    using inherited = CState;

    SStateDataMoveToPoint data;

public:
    using inherited::inherited;
    void configure(const StateParams& params) override { data = std::get<SStateDataMoveToPoint>(params); }
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};

class CStateMonsterMoveToPointEx : public CState
{
    using inherited = CState;

protected:
    SStateDataMoveToPointEx data;

public:
    using inherited::inherited;
    void configure(const StateParams& params) override { data = std::get<SStateDataMoveToPointEx>(params); }
    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
