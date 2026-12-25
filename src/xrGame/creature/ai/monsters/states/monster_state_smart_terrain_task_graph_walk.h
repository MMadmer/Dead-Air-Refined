#pragma once

#include "creature/ai/monsters/state.h"

class CALifeSmartTerrainTask;

class CStateMonsterSmartTerrainTaskGraphWalk : public CState
{
    using inherited = CState;

    CALifeSmartTerrainTask* m_task{};

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_start_conditions() override;
    bool check_completion() override;
};
