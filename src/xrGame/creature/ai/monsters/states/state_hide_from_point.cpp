#include "StdAfx.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"

void CStateMonsterHideFromPoint::initialize()
{
    inherited::initialize();

    object->path().prepare_builder();
}

void CStateMonsterHideFromPoint::execute()
{
    object->set_action(data.action.action);
    object->anim().SetSpecParams(data.action.spec_params);

    object->path().set_retreat_from_point(data.point);
    object->path().set_generic_parameters();

    if (data.accelerated)
    {
        object->anim().accel_activate(EAccelType(data.accel_type));
        object->anim().accel_set_braking(data.braking);
    }

    if (data.action.sound_type != u32(-1))
    {
        object->set_state_sound(data.action.sound_type, data.action.sound_delay == u32(-1));
    }
}

bool CStateMonsterHideFromPoint::check_completion()
{
    if (data.action.time_out != 0)
    {
        if (time_state_started + data.action.time_out < Device.dwTimeGlobal)
            return true;
    }

    return false;
}
