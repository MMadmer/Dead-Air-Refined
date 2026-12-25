#pragma once

#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

class CStateMonsterFindEnemyRun : public CState
{
    using inherited = CState;

    Fvector target_point{};
    u32 target_vertex{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_completion() override;
};
