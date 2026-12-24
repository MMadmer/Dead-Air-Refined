#pragma once

#include "ai/monsters/monster_brain.h"

class CBurer;

class CBurerBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CBurer* const object;

public:
    explicit CBurerBrain(CBurer* monster);

    bool holds(Skills::Word word, float value) override;

protected:
    void setup_substates() override;
};
