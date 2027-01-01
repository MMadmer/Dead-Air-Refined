////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_obstacles_path.cpp
//	Created 	: 18.04.2007
//  Modified 	: 18.04.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker movement manager: dynamic obstacles avoidance: build path
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_movement_manager_obstacles.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "level/level_path_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/detail_path_manager.h"
#include "creature/ground_route.h"

#include "base/ai_debug.h"
#include "base/detail_path_manager_space.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "object/obstacles_query.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/static_obstacles_avoider.h"
#include "xrNav/Path.h"
#include "creature/stalker_obstacles_data.h"

bool stalker_movement_manager_obstacles::simulate_path_navigation(CGroundRoute& route)
{
    const DetailPathManager::SDetailPathShape& line = route.line();
    Fvector current_position = object().Position();
    Fvector previous_position = current_position;
    u32 current_travel_point = 0;
    while (!line.completed(current_travel_point, !route.line_goes_on()))
    {
        m_static_obstacles.on_before_query();
        m_static_obstacles.query(current_position, previous_position);

        if (!m_static_obstacles.process_query(false))
        {
            m_last_fail_time = Device.dwTimeGlobal;
            m_failed_to_build_path = true;
            keep_old(route);
            return (false);
        }

        if (m_static_obstacles.need_path_to_rebuild())
            return (false);

        previous_position = current_position;
        current_position = Nav::ahead(line.m_path, current_position, current_travel_point,
            g_stalker_obstacles->checks_each);
    }

    return (true);
}

bool stalker_movement_manager_obstacles::goes_by_the_way_to(const u32 dest_vertex_id) const
{
    return !level_path().path().empty() && level_path().path().back() == dest_vertex_id && !detail().path().empty() &&
        detail().dest_vertex_id() == dest_vertex_id;
}

void stalker_movement_manager_obstacles::keep_old(CGroundRoute& route)
{
    if (!m_old_way_leads_there)
        return;

    route.keep_old();
    m_saved_current_iteration.swap(m_static_obstacles.current_iteration());
}

IC void stalker_movement_manager_obstacles::remove_query_objects(const Fvector& position, const float& radius)
{
    m_static_obstacles.inactive_query().remove_objects(position, radius);
    m_static_obstacles.active_query().remove_objects(position, radius);
}

void stalker_movement_manager_obstacles::begin_way(CGroundRoute& route)
{
    if (m_last_dest_vertex_id != level_path().dest_vertex_id())
        remove_query_objects(object().Position(), g_stalker_obstacles->left_behind);

    m_last_fail_time = 0;
    m_way_wanted = EWay::PastObstacles;

    m_old_way_leads_there = goes_by_the_way_to(route.question().to);
    if (m_old_way_leads_there)
        m_saved_current_iteration.copy(m_static_obstacles.current_iteration());
    m_static_obstacles.inactive_query().copy(m_static_obstacles.active_query());
    m_static_obstacles.inactive_query().update_objects(object().Position(), g_stalker_obstacles->known_within);

    if (!psAI_Flags.test(aiObstaclesAvoidingStatic))
        m_dynamic_obstacles.inactive_query().copy(m_dynamic_obstacles.active_query());
}

bool stalker_movement_manager_obstacles::find_way(CGroundRoute& route, const bool begins)
{
    if (!psAI_Flags.test(aiObstaclesAvoiding))
        return inherited::find_way(route, begins);

    if (begins)
        begin_way(route);
    m_failed_to_build_path = false;

    while (true)
    {
        const Nav::Outcome outcome = route.search();
        if (outcome == Nav::Outcome::More)
            return false;

        if (outcome == Nav::Outcome::NoWay && m_way_wanted == EWay::PastObstacles)
        {
            m_static_obstacles.clear();
            m_saved_current_iteration.clear();
            route.forget_unreachable();
            m_way_wanted = EWay::Straight;
            continue;
        }
        if (outcome == Nav::Outcome::NoWay && m_way_wanted == EWay::Straight)
        {
            m_last_fail_time = Device.dwTimeGlobal;
            m_failed_to_build_path = true;
            keep_old(route);
            Msg("! level path search failed for %s", object().cName().c_str());
            break;
        }
        if (m_way_wanted == EWay::Straight)
            m_way_wanted = EWay::Any;

        if (simulate_path_navigation(route) || m_failed_to_build_path)
            break;
    }

    m_last_dest_vertex_id = level_path().dest_vertex_id();
    return true;
}
