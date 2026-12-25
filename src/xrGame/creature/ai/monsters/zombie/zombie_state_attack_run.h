#pragma once

#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/ai_monster_defs.h"

class CStateZombieAttackRun : public CState
{
    using inherited = CState;

    TTime m_time_action_change{};
    EAction action{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;

    bool check_completion() override;
    bool check_start_conditions() override;

private:
    void choose_action();
};
