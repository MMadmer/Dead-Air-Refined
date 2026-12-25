#pragma once

#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/state.h"

class CBaseMonster;

// A state of a dog, which plays the scenes of its pack.
class CDogState : public CState
{
protected:
    using inherited = CState;

    PackScenes& scenes;

public:
    explicit CDogState(CBaseMonster* monster);
};
