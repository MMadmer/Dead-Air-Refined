#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterRestWalkGraph : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;

    void execute() override;
};
