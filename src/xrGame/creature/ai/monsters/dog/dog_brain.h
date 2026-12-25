#pragma once

#include "creature/ai/monsters/monster_brain.h"

class CBaseMonster;
namespace Skills { struct Condition; }

class PackScenes;

class CDogBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    PackScenes& m_scenes;
    bool m_engaged{};

public:
    CDogBrain(CBaseMonster* monster, PackScenes& scenes);

    void execute() override;
    bool holds(const Skills::Condition& condition) override;

protected:
    void chosen(u32 state) override;
    void entered() override;

private:
    void weigh_enemy();
};
