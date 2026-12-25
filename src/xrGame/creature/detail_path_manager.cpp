////////////////////////////////////////////////////////////////////////////
//	Module 		: detailed_path_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Detail path manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/detail_path_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/GameObject.h"
#include "level/restricted_object.h"
#include "xrNav/Path.h"

#ifdef DEBUG
#include "creature/CustomMonster.h"
#endif

CDetailPathManager::CDetailPathManager(CRestrictedObject* object)
{
    m_restricted_object = object;
}

CDetailPathManager::~CDetailPathManager() {}
void CDetailPathManager::reinit()
{
    m_actuality = false;
    m_failed = false;
    m_start_position = Fvector().set(0, 0, 0);
    m_dest_position = Fvector().set(0, 0, 0);
    m_current_travel_point = u32(-1);
    m_path_type = eDetailPathTypeSmooth;
    m_path.clear();
    m_desirable_mask = u32(-1);
    m_velocity_mask = 0;
    m_try_min_time = false;
    m_use_dest_orientation = false;
    m_state_patrol_path = false;
    m_time_path_built = 0;
    m_extrapolate_length = 8.f;
    m_distance_to_target = flt_max;
    m_distance_to_target_actual = false;
}

Fvector CDetailPathManager::direction() const
{
    if ((m_path.size() < 2) || (m_path.size() <= m_current_travel_point + 1))
        return (Fvector().set(0, 0, 1));

    Fvector direction;
    direction.sub(m_path[m_current_travel_point + 1].position, m_path[m_current_travel_point].position);

    if (direction.square_magnitude() < EPS_L)
        direction.set(0.f, 0.f, 1.f);
    else
        direction.normalize();

    return (direction);
}

bool CDetailPathManager::try_get_direction(Fvector& direction) const
{
    if ((m_path.size() < 2) || (m_path.size() <= m_current_travel_point + 1))
        return false;

    direction.sub(m_path[m_current_travel_point + 1].position, m_path[m_current_travel_point].position);

    if (direction.square_magnitude() < EPS_L)
        return false;
    else
        direction.normalize();

    return true;
}

void CDetailPathManager::adopt(SDetailPathShape& shape, const bool keep_walking, const bool wanted)
{
    const bool reaches_end = shape.reaches_end(m_state_patrol_path);
    if (keep_walking)
        m_failed = shape.m_failed;
    else
    {
        std::swap<SDetailPathShape>(*this, shape);
        m_current_travel_point = 0;
    }
    m_distance_to_target_actual = false;
    if (reaches_end)
    {
        m_actuality = wanted;
        m_time_path_built = Device.dwTimeGlobal;
    }
}

void CDetailPathManager::lead_to(const Fvector& position, const u32 vertex_id)
{
    VERIFY(!m_path.empty());
    // At the pace of the last stretch: a line may end with a stop.
    Nav::PathPoint from = m_path.back();
    from.velocity = m_path[m_path.size() > 1 ? m_path.size() - 2 : 0].velocity;
    SDetailPathShape shape;
    shape.m_path = {from, {position, vertex_id, from.velocity}};
    shape.m_corrected_dest_position = position;
    shape.m_last_patrol_point = 1;
    shape.m_dest_vertex_id = vertex_id;
    shape.m_failed = false;
    adopt(shape, false, true);
}

void CDetailPathManager::update_distance_to_target()
{
    m_distance_to_target_actual = true;
    m_distance_to_target = actual() && !path().empty() ? Nav::length_from(path(), curr_travel_point_index()) : 0.f;
}

void CDetailPathManager::on_travel_point_change(const u32& previous_travel_point_index)
{
    m_distance_to_target_actual = false;
}

u32 CDetailPathManager::location_on_path(const CGameObject* object, float distance, Fvector& result) const
{
    VERIFY(m_restricted_object);
    result = object->Position();
    u32 vertex_result = object->ai_location().level_vertex_id();
    if (!actual())
        return (vertex_result);

    if (path().empty())
        return (vertex_result);

    if (curr_travel_point_index() >= path().size() - 1)
        return (vertex_result);

    // Stretches are not added up. The scripts of formations take a place more than five metres from a follower for none and
    // send him to the leader himself, and on a path of short stretches that is what keeps him from running ahead.
    u32 ahead = curr_travel_point_index() + 1;
    while (ahead + 1 < path().size() && path()[ahead - 1].position.distance_to(path()[ahead].position) <= distance)
        ++ahead;
    result = path()[ahead].position;
    return (path()[ahead].vertex_id);
}
