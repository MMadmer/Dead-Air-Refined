#include "StdAfx.h"
#include "ai/monsters/states/monster_state_hitted_hide.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_path_builder_base.h"
#include "ai/monsters/monster_enemy_manager.h"
#include "ai/monsters/monster_hit_memory.h"
#include "ai/monsters/monster_sound_defs.h"
#include "GameObject.h"

void CStateMonsterHittedHide::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateMonsterHittedHide::execute()
{
    object->set_action(ACT_RUN);
    object->set_state_sound(MonsterSound::eMonsterSoundPanic);
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
    object->path().set_retreat_from_point(object->HitMemory.get_last_hit_position());
    object->path().set_generic_parameters();
}

bool CStateMonsterHittedHide::check_start_conditions()
{
    if (object->HitMemory.is_hit() && !object->EnemyMan.get_enemy())
        return true;
    return false;
}

bool CStateMonsterHittedHide::check_completion()
{
    const float dist = object->Position().distance_to(object->HitMemory.get_last_hit_position());

    // good dist
    if (dist < GOOD_DISTANCE_IN_COVER)
        return false;
    // +hide more than 3 sec
    if (time_state_started + MIN_HIDE_TIME > Device.dwTimeGlobal)
        return false;

    return true;
}
