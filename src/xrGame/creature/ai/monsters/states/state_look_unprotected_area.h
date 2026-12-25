#pragma once
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/states/state_data.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"

class CStateMonsterLookToUnprotectedArea : public CState
{
    using inherited = CState;

    SStateDataAction data;

    Fvector target_point{};

public:
    using inherited::inherited;

    void configure(const StateParams& params) override { data = std::get<SStateDataAction>(params); }

    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
