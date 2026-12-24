#include "StdAfx.h"
#include "monster_corpse_memory.h"
#include "basemonster/base_monster.h"
#include "memory_manager.h"
#include "visual_memory_manager.h"
#include "item_manager.h"

using Perception::Belief;

void CMonsterCorpseMemory::init_external(CBaseMonster* M, u32 lifetime_ms)
{
    monster = M;
    m_lifetime_ms = lifetime_ms;
}

void CMonsterCorpseMemory::update()
{
    for (const CGameObject* object : monster->memory().item().objects())
    {
        if (!monster->memory().visual().visible_now(object))
            continue;
        const CEntityAlive* corpse = smart_cast<const CEntityAlive*>(object);
        if (corpse && !corpse->g_Alive())
            add_corpse(corpse);
    }

    m_beliefs.review([&](const Belief& belief) {
        const CEntityAlive* corpse = MonsterBeliefs::creature(belief);
        return corpse && !corpse->g_Alive() && belief.e.t_observed + m_lifetime_ms >= Device.dwTimeGlobal &&
            corpse->m_fFood >= 1 && !const_cast<CEntityAlive*>(corpse)->is_locked_corpse();
    });
}

void CMonsterCorpseMemory::add_corpse(const CEntityAlive* corpse)
{
    if (const_cast<CEntityAlive*>(corpse)->is_locked_corpse())
        return;
    const Perception::Estimate seen = MonsterBeliefs::present(*corpse, Perception::Source::seen);
    m_beliefs.take(seen, false, Device.dwTimeGlobal, Device.dwFrame, MonsterBeliefs::newest_wins);
}

bool CMonsterCorpseMemory::is_valid_corpse(const CEntityAlive* corpse) const { return m_beliefs.find(corpse->ID()); }

const Belief* CMonsterCorpseMemory::nearest() const
{
    const Belief* found = nullptr;
    float least = flt_max;
    for (const Belief& belief : m_beliefs)
    {
        const float distance = belief.e.pos.distance_to(monster->Position());
        if (distance < least)
        {
            least = distance;
            found = &belief;
        }
    }
    return found;
}

void CMonsterCorpseMemory::remove_links(const IGameObject* object) { m_beliefs.forget(object->ID()); }
