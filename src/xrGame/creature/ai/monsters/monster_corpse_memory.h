#pragma once

#include "creature/ai/perception/beliefs.h"

class CEntityAlive;

class CBaseMonster;

// The bodies a mutant knows of and may eat.
class CMonsterCorpseMemory
{
    CBaseMonster* monster{};
    u32 m_lifetime_ms{};
    Perception::Beliefs m_beliefs;

public:
    void init_external(CBaseMonster* M, u32 lifetime_ms);
    void update();

    // The nearest one.
    [[nodiscard]] const Perception::Belief* nearest() const;

    void add_corpse(const CEntityAlive* corpse);
    [[nodiscard]] bool is_valid_corpse(const CEntityAlive* corpse) const;

    void clear() { m_beliefs.clear(); }
};
