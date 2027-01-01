#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_eat_drag.h"
#include "xrPhysics/IPHCapture.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/cover_point.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "creature/ai/monsters/states/monster_meal.h"
#include "creature/ai/monsters/states/monster_ways.h"

void CStateMonsterDrag::initialize()
{
    inherited::initialize();

    object->character_physics_support()->movement()->PHCaptureObject(
        const_cast<CEntityAlive*>(object->CorpseMan.get_corpse()));

    m_failed = false;

    IPHCapture* capture = object->character_physics_support()->movement()->PHCapture();
    if (capture && !capture->Failed())
    {
        const CCoverPoint* point = object->CoverMan->find_cover(
            object->Position(), g_monster_ways->hides.x, g_monster_ways->hides.y);
        if (point)
        {
            m_cover_position = point->position();
            m_cover_vertex_id = point->level_vertex_id();
        }
        else
        {
            m_cover_vertex_id = u32(-1);
        }
    }
    else
        m_failed = true;

    m_corpse_start_position = object->CorpseMan.get_corpse()->Position();

    object->path().prepare_builder();
}

void CStateMonsterDrag::execute()
{
    if (m_failed)
        return;

    object->set_action(ACT_DRAG);
    object->anim().SetSpecParams(ASP_MOVE_BKWD);

    if (m_cover_vertex_id != u32(-1))
    {
        object->path().set_target_point(m_cover_position, m_cover_vertex_id);
    }
    else
    {
        object->path().set_retreat_from_point(object->CorpseMan.get_corpse()->Position());
    }

    object->path().set_generic_parameters();
    object->anim().accel_activate(eAT_Calm);
}

void CStateMonsterDrag::finalize()
{
    inherited::finalize();

    if (object->character_physics_support()->movement()->PHCapture())
        object->character_physics_support()->movement()->PHReleaseObject();
}

void CStateMonsterDrag::critical_finalize()
{
    inherited::critical_finalize();

    if (object->character_physics_support()->movement()->PHCapture())
        object->character_physics_support()->movement()->PHReleaseObject();
}

bool CStateMonsterDrag::check_completion()
{
    if (m_failed)
    {
        return true;
    }

    if (!object->character_physics_support()->movement()->PHCapture())
    {
        return true;
    }

    if (m_cover_vertex_id != u32(-1))
    { // valid vertex so wait path end
        if (object->Position().distance_to(m_cover_position) < g_monster_meal->dragged_within)
            return true;
    }
    else
    { // invalid vertex so check distanced that passed
        if (m_corpse_start_position.distance_to(object->Position()) > g_monster_meal->dragged_no_farther)
            return true;
    }

    return false;
}
