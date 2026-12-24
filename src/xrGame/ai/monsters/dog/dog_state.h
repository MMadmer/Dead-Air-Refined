#pragma once

#include "ai/monsters/state.h"

class CAI_Dog;

// A state of a dog, which plays the scenes of its pack.
class CDogState : public CState
{
protected:
    using inherited = CState;

    CAI_Dog* const object;

public:
    explicit CDogState(CBaseMonster* monster);
};
