#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_angry.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/states/monster_search.h"

void CStateMonsterFindEnemyAngry::execute()
{
    object->set_action(ACT_STAND_IDLE);
    object->anim().SetSpecParams(ASP_THREATEN);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}

bool CStateMonsterFindEnemyAngry::check_completion()
{
    if (time_state_started + g_monster_search->threatens_for > Device.dwTimeGlobal)
        return false;
    return true;
}
