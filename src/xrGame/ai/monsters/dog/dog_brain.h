#pragma once

#include "ai/monsters/monster_brain.h"

class CAI_Dog;

class CDogBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CAI_Dog* const object;
    bool m_engaged{};

public:
    explicit CDogBrain(CAI_Dog* monster);

    void execute() override;
    bool holds(const Skills::Condition& condition) override;

protected:
    void chosen(u32 state) override;
    void entered() override;

private:
    void weigh_enemy();
};
