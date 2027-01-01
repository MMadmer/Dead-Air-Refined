#include "StdAfx.h"
#include "creature/ai/monsters/states/state_look_unprotected_area.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"

void CStateMonsterLookToUnprotectedArea::initialize()
{
    inherited::initialize();

    const float angle = ai().level_graph().vertex_high_cover_angle(
        object->ai_location().level_vertex_id(), deg2rad(g_monster_ways->cover_step), std::less<float>());

    Fvector dir;
    dir.set(1.f, 0.f, 0.f);
    dir.setHP(angle + PI, 0.f);
    dir.normalize();

    target_point.mad(object->Position(), dir, 1.f);
}

void CStateMonsterLookToUnprotectedArea::execute()
{
    object->anim().m_tAction = data.action;
    object->anim().SetSpecParams(data.spec_params);
    object->dir().face_target(target_point);

    if (data.sound_type != u32(-1))
    {
        if (data.sound_delay != u32(-1))
            object->sound().play(data.sound_type, 0, 0, data.sound_delay);
        else
            object->sound().play(data.sound_type);
    }
}

bool CStateMonsterLookToUnprotectedArea::check_completion()
{
    if (data.time_out != 0)
    {
        if (time_state_started + data.time_out < Device.dwTimeGlobal)
            return true;
    }
    else if (!object->control().direction().is_turning())
        return true;

    return false;
}
