#pragma once

#include "creature/ai/monsters/monster_brain.h"

class CBaseMonster;
namespace Skills { struct Condition; }

class CarryOff;

class CBloodsuckerBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CarryOff* const m_carries;

public:
    explicit CBloodsuckerBrain(CBaseMonster* monster);

    void execute() override;
    bool holds(const Skills::Condition& condition) override;
};
