#include "StdAfx.h"
#include "ai/monsters/states/monster_state_rest_sleep.h"
#include "ai/monsters/state_monster.h"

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
