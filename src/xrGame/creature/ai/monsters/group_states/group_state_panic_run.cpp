#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_panic_run.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_fear.h"

void CStateGroupPanicRun::initialize()
{
    inherited::initialize();

    object->path().prepare_builder();
}

void CStateGroupPanicRun::execute()
{
    object->set_action(ACT_RUN);
    object->set_state_sound(MonsterSound::eMonsterSoundPanic);
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);

    Fvector enemy2home = object->Home->get_home_point();
    enemy2home.sub(object->EnemyMan.get_enemy_position());
    enemy2home.normalize_safe();

    object->path().set_target_point(object->Home->get_place_in_max_home_to_direction(enemy2home));

    object->path().set_generic_parameters();
}
bool CStateGroupPanicRun::check_completion()
{
    const float dist_to_enemy = object->Position().distance_to(object->EnemyMan.get_enemy_position());
    const u32 time_delta = Device.dwTimeGlobal - object->EnemyMan.get_enemy_time_last_seen();

    if (dist_to_enemy < g_monster_fear->safe_beyond)
        return false;
    if (time_delta < g_monster_fear->safe_after)
        return false;

    return true;
}
