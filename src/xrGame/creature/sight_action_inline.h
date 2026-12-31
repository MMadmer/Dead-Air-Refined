////////////////////////////////////////////////////////////////////////////
//	Module 		: sight_action_inline.h
//	Created 	: 27.12.2003
//  Modified 	: 03.04.2004
//	Author		: Dmitriy Iassenev
//	Description : Sight action inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/GameObject.h"
#include "base/sight_manager_space.h"
#include "xrEngine/ObjectRef.h"

IC bool CSightAction::says_where() const
{
    switch (m_sight_type)
    {
    case SightManager::eSightTypeDirection: return _valid(m_vector3d) && !fis_zero(m_vector3d.square_magnitude());
    case SightManager::eSightTypePosition:
    case SightManager::eSightTypeFirePosition: return _valid(m_vector3d);
    default: return true;
    }
}

IC CSightAction::CSightAction()
    : m_sight_type(SightManager::eSightTypeCurrentDirection)
{
}

IC CSightAction::CSightAction(const ESightType& sight_type, bool torso_look, bool path)
    : m_sight_type(sight_type), m_torso_look(torso_look), m_path(path)
{
    aim_at_fire_position();
}

IC CSightAction::CSightAction(const ESightType& sight_type, const Fvector& vector3d, bool torso_look)
    : m_sight_type(sight_type), m_torso_look(torso_look), m_vector3d(vector3d)
{
    aim_at_fire_position();
}

IC CSightAction::CSightAction(const ESightType& sight_type, const Fvector* vector3d)
    : m_sight_type(sight_type)
{
    aim_at_fire_position();

    if (vector3d)
        m_vector3d = *vector3d;
}

IC void CSightAction::aim_at_fire_position()
{
    if (m_sight_type != SightManager::eSightTypeFirePosition)
        return;

    m_sight_type = SightManager::eSightTypePosition;
    m_torso_look = true;
}

IC bool CSightAction::operator==(const CSightAction& sight_action) const
{
    if (m_sight_type != sight_action.m_sight_type)
        return (false);

    switch (m_sight_type)
    {
    case SightManager::eSightTypeCurrentDirection: return (m_torso_look == sight_action.m_torso_look);
    case SightManager::eSightTypePathDirection: return (m_torso_look == sight_action.m_torso_look);
    case SightManager::eSightTypeDirection:
        return ((m_torso_look == sight_action.m_torso_look) && m_vector3d.similar(sight_action.m_vector3d));
    case SightManager::eSightTypePosition:
        return ((m_torso_look == sight_action.m_torso_look) && m_vector3d.similar(sight_action.m_vector3d));
    case SightManager::eSightTypeObject:
        return ((m_torso_look == sight_action.m_torso_look) && (m_object_to_look == sight_action.m_object_to_look));
    case SightManager::eSightTypeCover:
        return ((m_path == sight_action.m_path) && (m_torso_look == sight_action.m_torso_look));
    case SightManager::eSightTypeSearch:
        return ((m_path == sight_action.m_path) && (m_torso_look == sight_action.m_torso_look));
    case SightManager::eSightTypeCoverLookOver: return (m_time == sight_action.m_time);
    case SightManager::eSightTypeFireObject:
        return ((m_torso_look == sight_action.m_torso_look) && (m_object_to_look == sight_action.m_object_to_look));
    case SightManager::eSightTypeAnimationDirection: return (true);
    default: NODEFAULT;
    }
}

IC void CSightAction::set_vector3d(const Fvector& vector3d) { m_vector3d = vector3d; }
IC CSightAction::ESightType CSightAction::sight_type() const { return (m_sight_type); }
IC const CGameObject* CSightAction::object_to_look() const { return (m_object_to_look); }
IC const Fvector& CSightAction::vector3d() const { return (m_vector3d); }
IC u32 const& CSightAction::state_fire_object() const
{
    VERIFY(m_sight_type == SightManager::eSightTypeFireObject);
    return (m_state_fire_object);
}
