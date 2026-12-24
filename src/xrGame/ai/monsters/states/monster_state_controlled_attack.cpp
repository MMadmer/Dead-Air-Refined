#include "StdAfx.h"
#include "ai/monsters/states/monster_state_controlled_attack.h"
#include "ai/monsters/controlled_entity.h"
#include "ai/monsters/state_monster.h"

void CStateMonsterControlledAttack::initialize()
{
    inherited::initialize();
    object->EnemyMan.force_enemy(get_enemy());
}

void CStateMonsterControlledAttack::execute()
{
    object->EnemyMan.force_enemy(get_enemy());
    inherited::execute();
}

void CStateMonsterControlledAttack::finalize()
{
    inherited::finalize();
    object->EnemyMan.unforce_enemy();
}

void CStateMonsterControlledAttack::critical_finalize()
{
    inherited::critical_finalize();
    object->EnemyMan.unforce_enemy();
}

const CEntityAlive* CStateMonsterControlledAttack::get_enemy()
{
    return smart_cast<const CEntityAlive*>(object->m_controlled->get_data().m_object.get());
}
