#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterRestMoveToHomePoint : public CState
{
protected:
    using inherited = CState;

    u32 m_target_node{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_start_conditions() override;
    bool check_completion() override;
};
