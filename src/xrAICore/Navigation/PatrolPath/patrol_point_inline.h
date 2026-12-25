////////////////////////////////////////////////////////////////////////////
//	Module 		: patrol_point_inline.h
//	Created 	: 15.06.2004
//  Modified 	: 15.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Patrol point inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

inline bool CPatrolPoint::operator==(const CPatrolPoint&) const
{
    R_ASSERT(!"not implemented");
    return false;
}

IC const Fvector& CPatrolPoint::position() const
{
    return (m_position);
}

IC const u32& CPatrolPoint::flags() const
{
    return (m_flags);
}

IC const shared_str& CPatrolPoint::name() const
{
    return (m_name);
}

IC const u32& CPatrolPoint::level_vertex_id(
    [[maybe_unused]] const CLevelGraph* level_graph, [[maybe_unused]] const CGameLevelCrossTable* cross,
    [[maybe_unused]] const CGameGraph* game_graph) const
{
    return (m_level_vertex_id);
}

IC const GameGraph::_GRAPH_ID& CPatrolPoint::game_vertex_id(
    [[maybe_unused]] const CLevelGraph* level_graph, [[maybe_unused]] const CGameLevelCrossTable* cross,
    [[maybe_unused]] const CGameGraph* game_graph) const
{
    return (m_game_vertex_id);
}
