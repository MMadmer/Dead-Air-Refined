#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterRestSleep : public CState
{
    using inherited = CState;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
};
