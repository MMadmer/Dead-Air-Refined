#pragma once

#include "ai/monsters/monster_brain.h"

class CPsyDog;

class CPsyDogBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CPsyDog* const object;

public:
    explicit CPsyDogBrain(CPsyDog* monster);

    bool holds(const Skills::Condition& condition) override;
};
