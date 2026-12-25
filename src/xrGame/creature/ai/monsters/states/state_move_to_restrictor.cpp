#include "StdAfx.h"
#include "creature/ai/monsters/states/state_move_to_restrictor.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"

void CStateMonsterMoveToRestrictor::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();

    Fvector position;
    u32 node = object->control().path_builder().restrictions().accessible_nearest(object->Position(), position);
    object->path().set_target_point(ai().level_graph().vertex_position(node), node);
}

void CStateMonsterMoveToRestrictor::execute()
{
    object->set_action(ACT_RUN);

    object->anim().accel_activate(EAccelType(eAT_Aggressive));
    object->anim().accel_set_braking(true);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}

bool CStateMonsterMoveToRestrictor::check_start_conditions()
{
    return (!object->control().path_builder().accessible(object->Position()));
}

bool CStateMonsterMoveToRestrictor::check_completion()
{
    return (object->control().path_builder().accessible(object->Position()));
}
