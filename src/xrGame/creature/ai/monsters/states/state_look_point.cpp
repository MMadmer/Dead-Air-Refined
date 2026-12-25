#include "StdAfx.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/CustomMonster.h"
#include "creature/sound_player.h"

void CStateMonsterLookToPoint::execute()
{
    object->anim().m_tAction = data.action.action;
    object->anim().SetSpecParams(data.action.spec_params);
    object->dir().face_target(data.point, data.face_delay);

    if (data.action.sound_type != u32(-1))
    {
        if (data.action.sound_delay != u32(-1))
            object->sound().play(data.action.sound_type, 0, 0, data.action.sound_delay);
        else
            object->sound().play(data.action.sound_type);
    }
}

bool CStateMonsterLookToPoint::check_completion()
{
    if (data.action.time_out != 0)
    {
        if (time_state_started + data.action.time_out < Device.dwTimeGlobal)
            return true;
    }
    else if (!object->control().direction().is_turning())
        return true;
    return false;
}
