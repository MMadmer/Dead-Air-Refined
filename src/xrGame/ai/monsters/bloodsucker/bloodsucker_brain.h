#pragma once

#include "ai/monsters/monster_brain.h"

class CAI_Bloodsucker;

class CBloodsuckerBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CAI_Bloodsucker* const object;

public:
    explicit CBloodsuckerBrain(CAI_Bloodsucker* monster);

    void execute() override;
    bool holds(const Skills::Condition& condition) override;

private:
    void drag_prey();
};
