////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_restriction_inline.h
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker movement restriction inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/agent_location_manager.h"
#include "creature/agent_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/cover_point.h"

IC CStalkerMovementRestrictor::CStalkerMovementRestrictor(
    CAI_Stalker* object, bool use_enemy_info, bool notify_agent_manager)
{
    m_object = object;
    m_agent_manager = &object->agent_manager();
    m_use_enemy_info = use_enemy_info;
    m_notify_agent_manager = notify_agent_manager;
}

IC bool CStalkerMovementRestrictor::operator()(const CCoverPoint* cover) const
{
    return (m_agent_manager->location().suitable(m_object, cover, m_use_enemy_info));
}

IC float CStalkerMovementRestrictor::weight(const CCoverPoint* cover) const
{
    return (m_agent_manager->location().danger(cover, m_object));
}

IC void CStalkerMovementRestrictor::finalize(const CCoverPoint* cover) const
{
    if (m_notify_agent_manager)
        m_agent_manager->location().make_suitable(m_object, cover);
}
