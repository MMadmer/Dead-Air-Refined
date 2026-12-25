#include "StdAfx.h"
#include "ai/monsters/states/monster_state_rest_sleep.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/monster_sound_defs.h"

void CStateMonsterRestSleep::initialize()
{
    inherited::initialize();
    object->fall_asleep();
}

void CStateMonsterRestSleep::execute()
{
    object->set_action(ACT_SLEEP);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}

void CStateMonsterRestSleep::finalize()
{
    inherited::finalize();
    object->wake_up();
}

void CStateMonsterRestSleep::critical_finalize()
{
    inherited::critical_finalize();
    object->wake_up();
}
