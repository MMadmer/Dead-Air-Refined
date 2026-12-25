////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_location_manager_inline.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent location manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

class CAgentManager;

IC CAgentLocationManager::CAgentLocationManager(CAgentManager* object)
{
    VERIFY(object);
    m_object = object;
}

IC CAgentManager& CAgentLocationManager::object() const
{
    VERIFY(m_object);
    return (*m_object);
}

IC void CAgentLocationManager::clear() { m_danger_locations.clear(); }
const CAgentLocationManager::LOCATIONS& CAgentLocationManager::locations() const { return (m_danger_locations); }
