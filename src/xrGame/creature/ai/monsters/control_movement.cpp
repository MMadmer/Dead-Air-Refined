#include "StdAfx.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "creature/movement_manager.h"

void CControlMovement::reinit()
{
    inherited::reinit();

    m_velocity_current = 0.f;

    m_data.velocity_target = 0.f;
    m_data.acc = flt_max;
}

void CControlMovement::update_frame()
{
    velocity_lerp(m_velocity_current, m_data.velocity_target, m_data.acc, m_object->client_update_fdelta());

    m_object->m_fCurSpeed = m_velocity_current;
    // The animation of who stands before a door or a mover has no speed, and the way ahead is judged by the one it came with.
    if (!m_man->path_builder().waits())
        m_man->path_builder().set_desirable_speed(m_velocity_current);
}

float CControlMovement::real_velocity() { return m_object->drive().speed().value_or(m_velocity_current); }
