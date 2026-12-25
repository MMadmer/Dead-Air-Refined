////////////////////////////////////////////////////////////////////////////
//	Module 		: enemy_manager_inline.h
//	Created 	: 30.12.2003
//  Modified 	: 30.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Enemy manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/object_manager.h"
#include "xrEngine/ObjectRef.h"

IC u32 CEnemyManager::last_enemy_time() const { return (m_last_enemy_time); }
IC const CEntityAlive* CEnemyManager::last_enemy() const { return (m_last_enemy); }
IC CEnemyManager::USEFULE_CALLBACK& CEnemyManager::useful_callback() { return (m_useful_callback); }
IC void CEnemyManager::enable_enemy_change(const bool& value) { m_enable_enemy_change = value; }
IC bool CEnemyManager::enable_enemy_change() const { return (m_enable_enemy_change); }
IC CEntityAlive const* CEnemyManager::selected() const
{
    if (const CEntityAlive* enemy = m_smart_cover_enemy; enemy && enemy->g_Alive())
        return (enemy);

    return (inherited::selected());
}

IC void CEnemyManager::set_enemy(CEntityAlive const* enemy)
{
    VERIFY2(enemy, "Bad enemy!");
    VERIFY2(enemy->g_Alive(), "Enemy is already dead!");

    m_smart_cover_enemy = enemy;
}

IC void CEnemyManager::invalidate_enemy() { m_smart_cover_enemy = nullptr; }
