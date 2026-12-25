#pragma once

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/states/monster_state_rest.h"
#include "ai/monsters/skills.h"

// Drifts along the graph when nothing holds it, and never lies down.
class CPoltergeistStateRest : public CStateMonsterRest
{
    using inherited = CStateMonsterRest;

public:
    using inherited::inherited;

protected:
    std::span<const Skills::Row> rows() const override { return BrainRows::poltergeist_rest; }
};
