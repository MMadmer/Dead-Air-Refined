#include "StdAfx.h"
#include "ai/monsters/states/monster_state_hitted_moveout.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/control_path_builder.h"
#include "ai/monsters/control_path_builder_base.h"
#include "ai/monsters/monster_hit_memory.h"
#include "ai/monsters/monster_sound_defs.h"
#include "detail_path_manager.h"
#include "GameObject.h"
#include "movement_manager.h"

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
