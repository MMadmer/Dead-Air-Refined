#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterFindEnemyAngry : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;

    void execute() override;
    bool check_completion() override;
};
