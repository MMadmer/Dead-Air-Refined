#include "StdAfx.h"
#include "monster_corpse_manager.h"
#include "basemonster/base_monster.h"
#include "ai/monsters/monster_beliefs.h"
#include "ai/monsters/monster_corpse_memory.h"
#include "ai/perception/beliefs.h"
#include "Entity.h"
#include "entity_alive.h"
#include "GameObject.h"

CMonsterCorpseManager::CMonsterCorpseManager()
{
    monster = nullptr;
    forced = false;
}

CMonsterCorpseManager::~CMonsterCorpseManager() {}
void CMonsterCorpseManager::init_external(CBaseMonster* M) { monster = M; }
void CMonsterCorpseManager::update()
{
    if (forced)
    {
        if (!corpse || corpse->m_fFood < 1)
        {
            corpse = nullptr;
            return;
        }
    }
    else
    {
        recall();
    }
}

void CMonsterCorpseManager::recall()
{
    const Perception::Belief* belief = monster->CorpseMemory.nearest();
    corpse = belief ? MonsterBeliefs::creature(*belief) : nullptr;
    if (corpse && const_cast<CEntityAlive*>(corpse.get())->is_locked_corpse())
        corpse = nullptr;
    if (!corpse)
        return;
    position = belief->e.pos;
}

void CMonsterCorpseManager::force_corpse(const CEntityAlive* corpse)
{
    this->corpse = corpse;
    position = corpse->Position();

    forced = true;
}

void CMonsterCorpseManager::unforce_corpse()
{
    recall();
    forced = false;
}

void CMonsterCorpseManager::reinit()
{
    corpse = nullptr;
    forced = false;
}
