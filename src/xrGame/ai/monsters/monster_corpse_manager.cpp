#include "StdAfx.h"
#include "monster_corpse_manager.h"
#include "basemonster/base_monster.h"

CMonsterCorpseManager::CMonsterCorpseManager()
{
    monster = nullptr;
    corpse = nullptr;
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
    if (corpse && const_cast<CEntityAlive*>(corpse)->is_locked_corpse())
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

void CMonsterCorpseManager::remove_links(const IGameObject* O)
{
    if (corpse == O)
    {
        corpse = nullptr;
    }
}
