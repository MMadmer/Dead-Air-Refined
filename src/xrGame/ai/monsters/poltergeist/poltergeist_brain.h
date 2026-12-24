#pragma once

#include "ai/monsters/monster_brain.h"

class CPoltergeist;

class CPoltergeistBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CPoltergeist* const object;

public:
    explicit CPoltergeistBrain(CPoltergeist* monster);

    bool holds(const Skills::Condition& condition) override;
};
