#include "StdAfx.h"
#include "creature/ai/monsters/monster_event_manager.h"

CMonsterEventManager::CMonsterEventManager() {}
CMonsterEventManager::~CMonsterEventManager() { clear(); }

void CMonsterEventManager::clear()
{
    for (auto I_map = m_event_storage.begin(); I_map != m_event_storage.end(); ++I_map)
    {
        I_map->second.clear();
    }

    m_event_storage.clear();
}
