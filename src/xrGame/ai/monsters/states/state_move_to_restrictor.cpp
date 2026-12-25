#include "StdAfx.h"
#include "ai/monsters/states/state_move_to_restrictor.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/control_path_builder_base.h"
#include "ai/monsters/monster_sound_defs.h"
#include "ai_space.h"
#include "GameObject.h"
#include "movement_manager.h"
#include "restricted_object.h"
#include "xrEngine/Feel_Touch.h"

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
