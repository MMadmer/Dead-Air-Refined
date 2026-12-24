#pragma once

#include "ai/monsters/state.h"

class CStateMonsterAttackRun : public CState
{
    using inherited = CState;

    TTime m_time_path_rebuild{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_completion() override;
    bool check_start_conditions() override;
};
