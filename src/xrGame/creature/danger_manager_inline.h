////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_manager_inline.h
//	Created 	: 11.02.2005
//  Modified 	: 11.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/danger_object.h"

class CCustomMonster;

IC CDangerManager::CDangerManager(CCustomMonster* object)
{
    VERIFY(object);
    m_object = object;
}

IC void CDangerManager::reset()
{
    m_objects.clear();
    m_selected = nullptr;
}

IC const CDangerObject* CDangerManager::selected() const
{
    return m_selected && !m_selected->lost() ? m_selected : nullptr;
}
IC const CDangerManager::OBJECTS& CDangerManager::objects() const { return (m_objects); }
IC u32 CDangerManager::time_line() const { return (m_time_line); }
IC void CDangerManager::time_line(u32 value) { m_time_line = value; }
