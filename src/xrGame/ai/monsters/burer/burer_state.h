#pragma once

#include "ai/monsters/state.h"

class CBurerState : public CState
{
protected:
    using inherited = CState;

public:
    using inherited::inherited;

protected:
    // Stands and turns to the enemy.
    void face_enemy();
};
