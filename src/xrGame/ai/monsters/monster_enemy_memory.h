#pragma once

#include "monster_beliefs.h"

class CBaseMonster;
class IGameObject;

// The enemies a mutant knows of: a view of its beliefs that says who of them matters most.
class CMonsterEnemyMemory
{
    CBaseMonster* monster{};
    u32 m_lifetime_ms{};
    Perception::Beliefs m_beliefs;

public:
    void init_external(CBaseMonster* M, u32 lifetime_ms);
    // Takes in what the senses tell now and forgets who is no enemy any more.
    void update();

    // The most dangerous of the enemies, one at home before any other.
    [[nodiscard]] const Perception::Belief* best() const;
    [[nodiscard]] const Perception::Belief* belief(u16 id) const { return m_beliefs.find(id); }
    [[nodiscard]] const Perception::Beliefs& beliefs() const { return m_beliefs; }
    // Where the monster takes the creature to be.
    [[nodiscard]] Fvector place(const CEntityAlive& enemy) const;
    [[nodiscard]] u32 count() const { return u32(m_beliefs.size()); }

    // A word of a creature: whether it is an enemy the next update tells.
    void learn(const CEntityAlive& enemy, Perception::Source source);
    void learn(const CEntityAlive& enemy, Perception::Estimate estimate);

    void clear() { m_beliefs.clear(); }
    void remove_links(const IGameObject* object);

private:
    [[nodiscard]] float danger(const Perception::Belief& belief) const;
};
