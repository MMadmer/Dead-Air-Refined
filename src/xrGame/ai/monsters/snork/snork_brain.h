#pragma once

#include "ai/monsters/monster_brain.h"

class CSnork;

class CSnorkBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CSnork* const object;

public:
    explicit CSnorkBrain(CSnork* monster);

protected:
    void entered() override;
};
