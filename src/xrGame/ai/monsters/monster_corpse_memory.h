#pragma once

#include "monster_beliefs.h"

class CBaseMonster;
class IGameObject;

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
    void remove_links(const IGameObject* object);
};
