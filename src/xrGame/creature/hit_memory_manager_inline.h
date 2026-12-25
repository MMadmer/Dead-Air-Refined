////////////////////////////////////////////////////////////////////////////
//	Module 		: hit_memory_manager_inline.h
//	Created 	: 25.12.2003
//  Modified 	: 25.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Hit memory manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/memory_space.h"
#include "xrEngine/ObjectRef.h"

class CAI_Stalker;
class CCustomMonster;

IC CHitMemoryManager::CHitMemoryManager(CCustomMonster* object, CAI_Stalker* stalker)
{
    VERIFY(object);
    m_object = object;
    m_stalker = stalker;
    m_selected_hit = nullptr;
}

IC const CHitMemoryManager::HITS& CHitMemoryManager::objects() const
{
    VERIFY(m_hits);
    return (*m_hits);
}

IC const CHitMemoryManager::CHitObject* CHitMemoryManager::hit() const
{
    return m_selected_hit && !m_selected_hit->m_object.lost() ? m_selected_hit : nullptr;
}

IC void CHitMemoryManager::set_squad_objects(xr_vector<CHitObject>* squad_objects) { m_hits = squad_objects; }
IC CCustomMonster& CHitMemoryManager::object() const
{
    VERIFY(m_object);
    return (*m_object);
}
