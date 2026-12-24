#include "StdAfx.h"
#include "ai/monsters/states/monster_state_panic_run.h"
#include "ai/monsters/state_monster.h"

void CStateMonsterPanicRun::initialize()
{
    inherited::initialize();

    object->path().prepare_builder();
}

void CStateMonsterPanicRun::execute()
{
    object->set_action(ACT_RUN);
    object->set_state_sound(MonsterSound::eMonsterSoundPanic);
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
    object->path().set_retreat_from_point(object->EnemyMan.get_enemy_position());
    object->path().set_generic_parameters();
}
bool CStateMonsterPanicRun::check_completion()
{
    const float dist_to_enemy = object->Position().distance_to(object->EnemyMan.get_enemy_position());
    const u32 time_delta = Device.dwTimeGlobal - object->EnemyMan.get_enemy_time_last_seen();

    if (dist_to_enemy < MIN_DIST_TO_ENEMY)
        return false;
    if (time_delta < MIN_UNSEEN_TIME)
        return false;

    return true;
}
