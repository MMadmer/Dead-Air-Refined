#include "StdAfx.h"
#include "monster_corpse_memory.h"
#include "basemonster/base_monster.h"
#include "memory_manager.h"
#include "visual_memory_manager.h"
#include "item_manager.h"
#include "xrEngine/ObjectRef.h"
#include "ai/monsters/monster_beliefs.h"
#include "CustomMonster.h"
#include "Entity.h"
#include "entity_alive.h"
#include "GameObject.h"
#include "object_manager.h"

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
    MonsterBeliefs::learn(m_beliefs, *corpse, MonsterBeliefs::present(*corpse, Perception::Source::seen));
}

bool CMonsterCorpseMemory::is_valid_corpse(const CEntityAlive* corpse) const
{
    return MonsterBeliefs::about(m_beliefs, corpse->ID());
}

const Belief* CMonsterCorpseMemory::nearest() const
{
    const Belief* found = nullptr;
    float least = flt_max;
    for (const Belief& belief : m_beliefs)
    {
        if (!g_objects.holds(belief.object))
            continue;
        const float distance = belief.e.pos.distance_to(monster->Position());
        if (distance < least)
        {
            least = distance;
            found = &belief;
        }
    }
    return found;
}
