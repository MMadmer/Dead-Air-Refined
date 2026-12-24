#include "StdAfx.h"
#include "ai/monsters/states/monster_state_find_enemy_walk.h"
#include "ai/monsters/state_monster.h"

void CStateMonsterFindEnemyWalkAround::execute()
{
    object->set_action(ACT_STAND_IDLE);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}
