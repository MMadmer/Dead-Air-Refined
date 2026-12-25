#include "StdAfx.h"
#include "ai/monsters/states/monster_state_find_enemy_walk.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/monster_sound_defs.h"

void CStateMonsterFindEnemyWalkAround::execute()
{
    object->set_action(ACT_STAND_IDLE);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}
