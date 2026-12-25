// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/mind_control.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/controlled_entity.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "object/Entity.h"
#include "object/entity_alive.h"

void MindControl::load(pcstr section)
{
    m_most = pSettings->r_u8(section, "Max_Controlled_Count");
    m_servants.reserve(m_most);
}

void MindControl::begin_think()
{
    for (const CBaseMonster* const servant : m_servants)
    {
        if (const CEntityAlive* const enemy = servant->EnemyMan.get_enemy())
            body.EnemyMemory.learn(*enemy, servant->EnemyMan.word());
    }
}

void MindControl::update()
{
    if (!body.g_Alive() || m_servants.size() >= m_most)
        return;

    CBaseMonster* const monster = smart_cast<CBaseMonster*>(const_cast<CEntityAlive*>(body.EnemyMan.get_enemy()));
    CControlledEntity* const taken = monster ? monster->m_controlled.get() : nullptr;
    if (!taken || taken->is_under_control())
        return;
    taken->take(*this);
    m_servants.push_back(monster);
}

void MindControl::lose(const CBaseMonster& servant)
{
    const auto it = std::ranges::find(m_servants, &servant);
    if (it == m_servants.end())
        return;
    *it = m_servants.back();
    m_servants.pop_back();
}

void MindControl::free_all()
{
    for (CBaseMonster* const servant : m_servants)
        servant->m_controlled->free();
    m_servants.clear();
}
