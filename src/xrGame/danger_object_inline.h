////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_object_inline.h
//	Created 	: 14.02.2005
//  Modified 	: 14.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger object inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "entity_alive.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

IC CDangerObject::CDangerObject(const CEntityAlive* object, const Fvector& position, u32 time, const EDangerType& type,
    const EDangerPerceiveType& perceive_type, const IGameObject* dependent_object)
{
    m_object = object;
    m_dependent_object = dependent_object;
    m_position = position;
    m_time = time;
    m_type = type;
    m_perceive_type = perceive_type;
}

IC const CEntityAlive* CDangerObject::object() const { return (m_object); }
IC const Fvector& CDangerObject::position() const { return (m_position); }
IC u32 CDangerObject::time() const { return (m_time); }
IC CDangerObject::EDangerType CDangerObject::type() const { return (m_type); }
IC CDangerObject::EDangerPerceiveType CDangerObject::perceive_type() const { return (m_perceive_type); }
IC const IGameObject* CDangerObject::dependent_object() const { return (m_dependent_object); }
IC bool CDangerObject::operator==(const CDangerObject& object) const
{
    return m_object.handle() == object.m_object.handle() && type() == object.type() &&
        perceive_type() == object.perceive_type();
}
