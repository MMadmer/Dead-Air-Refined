////////////////////////////////////////////////////////////////////////////
//	Module 		: detailed_path_manager_inline.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Detail path manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "detail_path_manager_space.h"
#include "PHMovementControl.h"
#include "xrEngine/Feel_Touch.h"

IC bool CDetailPathManager::actual() const { return (m_actuality); }
IC void CDetailPathManager::keep_actual_if(const bool same)
{
    m_actuality = m_actuality && same;
    m_changes += !same;
}

IC void CDetailPathManager::make_inactual() { keep_actual_if(false); }
IC bool CDetailPathManager::failed() const { return (m_failed); }
IC bool CDetailPathManager::completed(
    const Fvector& position, bool bRealCompleted, const u32& travel_point_point_index) const
{
    return SDetailPathShape::completed(travel_point_point_index, bRealCompleted || !m_state_patrol_path);
}

IC bool CDetailPathManager::completed(const Fvector& position, bool bRealCompleted) const
{
    return (completed(position, bRealCompleted, m_current_travel_point));
}

IC const xr_vector<DetailPathManager::STravelPathPoint>& CDetailPathManager::path() const { return (m_path); }
IC xr_vector<DetailPathManager::STravelPathPoint>& CDetailPathManager::path() { return (m_path); }
IC const DetailPathManager::STravelPathPoint& CDetailPathManager::curr_travel_point() const
{
    return (m_path[curr_travel_point_index()]);
}

IC u32 CDetailPathManager::curr_travel_point_index() const
{
    VERIFY2(!m_path.empty() && (m_current_travel_point < m_path.size()),
        make_string("path[%d], current[%d]", m_path.size(), m_current_travel_point));
    return (m_current_travel_point);
}

IC void CDetailPathManager::set_dest_position(const Fvector& dest_position)
{
#ifdef DEBUG
    if (!(!m_restricted_object || m_restricted_object->accessible(dest_position)))
    {
        xrDebug::LogStackTrace("error call stack");
    }
#endif // DEBUG
    THROW2(!m_restricted_object || m_restricted_object->accessible(dest_position),
        "Old movement destination is not accessible after changing restrictions!");

    keep_actual_if(m_dest_position.similar(dest_position, .1f));
    m_dest_position = dest_position;
}

IC void CDetailPathManager::set_dest_direction(const Fvector& dest_direction)
{
    keep_actual_if(m_dest_direction.similar(dest_direction));
    m_dest_direction = dest_direction;
}

IC const Fvector& CDetailPathManager::dest_position() const { return (m_dest_position); }
IC const Fvector& CDetailPathManager::dest_direction() const { return (m_dest_direction); }
IC void CDetailPathManager::set_path_type(const EDetailPathType path_type)
{
    keep_actual_if(path_type == m_path_type);
    m_path_type = path_type;
}

IC void CDetailPathManager::set_velocity_mask(const u32 velocity_mask)
{
    keep_actual_if(velocity_mask == m_velocity_mask);
    m_velocity_mask = velocity_mask;
}

IC const u32 CDetailPathManager::velocity_mask() const { return (m_velocity_mask); }
IC void CDetailPathManager::set_desirable_mask(const u32 desirable_mask)
{
    keep_actual_if(desirable_mask == m_desirable_mask);
    m_desirable_mask = desirable_mask;
}

IC const u32 CDetailPathManager::desirable_mask() const { return (m_desirable_mask); }
IC void CDetailPathManager::set_try_min_time(const bool try_min_time)
{
    keep_actual_if(try_min_time == m_try_min_time);
    m_try_min_time = try_min_time;
}

IC const bool CDetailPathManager::try_min_time() const { return (m_try_min_time); }
IC void CDetailPathManager::set_use_dest_orientation(const bool use_dest_orientation)
{
    keep_actual_if(use_dest_orientation == m_use_dest_orientation);
    m_use_dest_orientation = use_dest_orientation;
}

IC const bool CDetailPathManager::use_dest_orientation() const { return (m_use_dest_orientation); }
IC void CDetailPathManager::set_state_patrol_path(const bool state_patrol_path)
{
    keep_actual_if(state_patrol_path == m_state_patrol_path);
    m_state_patrol_path = state_patrol_path;
}

IC bool CDetailPathManager::state_patrol_path() const { return (m_state_patrol_path); }
IC const u32 CDetailPathManager::time_path_built() const { return (m_time_path_built); }
IC void CDetailPathManager::add_velocity(const u32& velocity_id, const STravelParams& params)
{
    m_movement_params.insert_or_assign(velocity_id, params);
}

IC void CDetailPathManager::extrapolate_length(float extrapolate_length)
{
    keep_actual_if(fsimilar(m_extrapolate_length, extrapolate_length));
    m_extrapolate_length = extrapolate_length;
}

IC float CDetailPathManager::extrapolate_length() const { return (m_extrapolate_length); }
IC const CDetailPathManager::VELOCITIES& CDetailPathManager::velocities() const { return (m_movement_params); }
IC const float& CDetailPathManager::distance_to_target()
{
    if (m_distance_to_target_actual)
        return (m_distance_to_target);

    update_distance_to_target();
    return (m_distance_to_target);
}

IC const u32& CDetailPathManager::dest_vertex_id() const { return (m_dest_vertex_id); }
IC const u32& CDetailPathManager::last_patrol_point() const { return (m_last_patrol_point); }
