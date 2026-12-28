////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_patrol_path_manager.cpp
//	Created 	: 01.11.2005
//  Modified 	: 22.11.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife monster patrol path manager class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_monster_patrol_path_manager.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_point.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife/alife_movement_manager_holder.h"
#include "alife/xrServer_Objects_ALife.h"

#include <algorithm>
#include <utility>

namespace
{
// Null when there is no path or it has no such point.
const CPatrolPath::CVertex* patrol_vertex(const CPatrolPath* const path, const u32 index)
{
    return path ? path->vertex(index) : nullptr;
}
} // namespace

CALifeMonsterPatrolPathManager::CALifeMonsterPatrolPathManager(object_type* object)
{
    VERIFY(object);
    m_object = object;

    m_path = nullptr;

    m_actual = true;
    m_completed = true;

    m_current_vertex_index = u32(-1);
    m_previous_vertex_index = u32(-1);
    m_start_vertex_index = u32(-1);

    start_type(ePatrolStartTypeNearest);
    route_type(ePatrolRouteTypeContinue);
    use_randomness(true);
}

void CALifeMonsterPatrolPathManager::path(const shared_str& path_name) { path(ai().patrol_paths().path(path_name)); }

// Who has no point to go to stays where he is.
const CALifeMonsterPatrolPathManager::_GRAPH_ID& CALifeMonsterPatrolPathManager::target_game_vertex_id() const
{
    const auto* const vertex = patrol_vertex(m_path, m_current_vertex_index);
    return vertex ? vertex->data().game_vertex_id() : object().get_object().m_tGraphID;
}

const u32& CALifeMonsterPatrolPathManager::target_level_vertex_id() const
{
    const auto* const vertex = patrol_vertex(m_path, m_current_vertex_index);
    return vertex ? vertex->data().level_vertex_id() : object().get_object().m_tNodeID;
}

const Fvector& CALifeMonsterPatrolPathManager::target_position() const
{
    const auto* const vertex = patrol_vertex(m_path, m_current_vertex_index);
    return vertex ? vertex->data().position() : object().get_object().o_Position;
}

void CALifeMonsterPatrolPathManager::select_nearest()
{
    m_current_vertex_index = u32(-1);
    Fvector global_position = ai().game_graph().vertex(object().get_object().m_tGraphID)->game_point();
    float best_distance = flt_max;
    CPatrolPath::const_vertex_iterator I = path().vertices().begin();
    CPatrolPath::const_vertex_iterator E = path().vertices().end();
    for (; I != E; ++I)
    {
        if ((*I).second->data().game_vertex_id() == object().get_object().m_tGraphID)
        {
            m_current_vertex_index = (*I).second->vertex_id();
            break;
        }

        float distance =
            global_position.distance_to(ai().game_graph().vertex((*I).second->data().game_vertex_id())->game_point());

        if (distance >= best_distance)
            continue;

        best_distance = distance;
        m_current_vertex_index = (*I).second->vertex_id();
    }

    VERIFY(m_current_vertex_index < path().vertices().size());
}

void CALifeMonsterPatrolPathManager::actualize()
{
    m_current_vertex_index = u32(-1);
    m_previous_vertex_index = u32(-1);
    m_actual = true;
    m_completed = false;

    switch (start_type())
    {
    case ePatrolStartTypeFirst:
    {
        m_current_vertex_index = 0;
        break;
    }
    case ePatrolStartTypeLast:
    {
        m_current_vertex_index = u32(path().vertices().size() - 1);
        break;
    }
    case ePatrolStartTypeNearest:
    {
        select_nearest();
        break;
    }
    case ePatrolStartTypePoint:
    {
        m_current_vertex_index = m_start_vertex_index;
        break;
    }
    // the next point is a start of the online path alone, the exported start_type refuses it
    default: NODEFAULT;
    };

    VERIFY(path().vertices().size() > m_current_vertex_index);
}

bool CALifeMonsterPatrolPathManager::location_reached() const
{
    if (object().get_object().m_tGraphID != target_game_vertex_id())
        return (false);

    if (object().get_object().m_tNodeID != target_level_vertex_id())
        return (false);

    return (true);
}

void CALifeMonsterPatrolPathManager::navigate()
{
    const auto* const vertex = patrol_vertex(m_path, m_current_vertex_index);
    if (!vertex)
    {
        m_completed = true;
        return;
    }

    const auto& edges = vertex->edges();
    const auto leads_back = [this](const auto& edge) { return edge.vertex_id() == m_previous_vertex_index; };
    const u32 ahead = u32(edges.size() - std::ranges::count_if(edges, leads_back));
    if (!ahead)
    {
        // The end of the way: back by the one it came by, or it is over.
        if (route_type() == ePatrolRouteTypeContinue && !edges.empty())
            m_previous_vertex_index = std::exchange(m_current_vertex_index, edges.front().vertex_id());
        else
            m_completed = true;
        return;
    }

    u32 before = use_randomness() ? u32(Random.randI(s32(ahead))) : 0;
    for (const auto& edge : edges)
    {
        if (leads_back(edge))
            continue;
        if (!before--)
        {
            m_previous_vertex_index = std::exchange(m_current_vertex_index, edge.vertex_id());
            return;
        }
    }
}

void CALifeMonsterPatrolPathManager::update()
{
    if (!m_path)
        return;

    if (completed())
        return;

    if (!actual())
        actualize();

    if (!location_reached())
        return;

    navigate();
}
