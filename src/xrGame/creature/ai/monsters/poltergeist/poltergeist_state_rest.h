#pragma once

#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/states/monster_state_rest.h"
#include "creature/ai/monsters/skills.h"

// Drifts along the graph when nothing holds it, and never lies down.
class CPoltergeistStateRest : public CStateMonsterRest
{
    using inherited = CStateMonsterRest;

public:
    using inherited::inherited;

protected:
    std::span<const Skills::Row> rows() const override { return BrainRows::poltergeist_rest; }
};
