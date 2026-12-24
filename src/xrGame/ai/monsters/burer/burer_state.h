#pragma once

#include "ai/monsters/state.h"

class CBurer;

class CBurerState : public CState
{
protected:
    using inherited = CState;

    CBurer* const object;

public:
    explicit CBurerState(CBaseMonster* monster);
};
