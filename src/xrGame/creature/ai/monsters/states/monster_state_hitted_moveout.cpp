#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_hitted_moveout.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/detail_path_manager.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"

void CStateMonsterHittedMoveOut::initialize()
{
    inherited::initialize();
    select_target();
    object->path().prepare_builder();
}

void CStateMonsterHittedMoveOut::execute()
{
    if (object->control().path_builder().detail().time_path_built() > time_state_started)
    {
        if (object->control().path_builder().is_path_end(DIST_TO_PATH_END))
            select_target();
    }

    if (target.node != u32(-1))
        object->path().set_target_point(target.position, target.node);
    else
        object->path().set_target_point(object->HitMemory.get_last_hit_position());

    const float dist = object->HitMemory.get_last_hit_position().distance_to(object->Position());

    if (dist > 10.f)
        object->set_action(ACT_WALK_FWD);
    else
        object->set_action(ACT_STEAL);

    object->anim().accel_deactivate();
    object->anim().accel_set_braking(false);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}

bool CStateMonsterHittedMoveOut::check_completion()
{
    if (object->HitMemory.get_last_hit_time() > time_state_started)
        return true;

    const float dist = object->HitMemory.get_last_hit_position().distance_to(object->Position());
    if (dist < DIST_TO_HIT_POINT)
        return true;

    return false;
}

void CStateMonsterHittedMoveOut::select_target()
{
    if (!object->GetCoverCloseToPoint(
        object->HitMemory.get_last_hit_position(), 10.f, 20.f, 0.f, 15.f, target.position, target.node))
    {
        target.node = u32(-1);
    }
}
