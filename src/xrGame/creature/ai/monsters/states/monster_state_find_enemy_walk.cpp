#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_walk.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_sound_defs.h"

void CStateMonsterFindEnemyWalkAround::execute()
{
    object->set_action(ACT_STAND_IDLE);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}
