#pragma once

#include "creature/ai/monsters/monster_brain.h"

class CBaseMonster;
namespace Skills { struct Condition; }

class Phantoms;

class CPsyDogBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    const Phantoms& m_phantoms;

public:
    CPsyDogBrain(CBaseMonster* monster, const Phantoms& phantoms);

    bool holds(const Skills::Condition& condition) override;
};
