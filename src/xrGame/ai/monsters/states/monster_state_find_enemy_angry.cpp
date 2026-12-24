#include "StdAfx.h"
#include "ai/monsters/states/monster_state_find_enemy_angry.h"
#include "ai/monsters/state_monster.h"

void CStateMonsterFindEnemyAngry::execute()
{
    object->set_action(ACT_STAND_IDLE);
    object->anim().SetSpecParams(ASP_THREATEN);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}

bool CStateMonsterFindEnemyAngry::check_completion()
{
    if (time_state_started + 4000 > Device.dwTimeGlobal)
        return false;
    return true;
}
