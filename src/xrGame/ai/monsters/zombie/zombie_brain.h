#pragma once

#include "ai/monsters/monster_brain.h"

class CZombie;

class CZombieBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CZombie* const object;

public:
    explicit CZombieBrain(CZombie* monster);

    bool holds(Skills::Word word, float value) override;
};
