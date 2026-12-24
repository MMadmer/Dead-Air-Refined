// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"

#include "ground_space.h"

#include "Navigation/graph_engine.h"
#include "Navigation/level_graph.h"
#include "xrAICore/AISpaceBase.hpp"

bool CGroundSpace::search_nodes(const Nav::Query& query, xr_vector<u32>& way) const
{
    const GraphEngineSpace::CBaseParameters plain{type_max<float>, u32(-1), query.visits};
    if (!query.links)
        return m_ai.graph_engine().search(m_ai.level_graph(), query.from, query.to, &way, plain);

    GraphEngineSpace::CLinkedPathParameters linked{query.links};
    static_cast<GraphEngineSpace::CBaseParameters&>(linked) = plain;
    return m_ai.graph_engine().search(m_ai.level_graph(), query.from, query.to, &way, linked);
}

bool CGroundSpace::search_pieces(const LevelGraph::CPieces& pieces, const Nav::Query& query, xr_vector<u32>& way) const
{
    const CLevelGraph& graph = m_ai.level_graph();
    LevelGraph::SLongWay plan;
    if (!pieces.find(graph.access_mask(), query.from, query.to, query.links, plan))
        return false;

    xr_vector<bool> clusters(pieces.cluster_count());
    const GraphEngineSpace::CConfinedPathParameters confined{query.links, pieces, clusters};
    xr_vector<u32> whole, leg_way;
    for (const LevelGraph::SLongWay::SLeg& leg : plan.legs)
    {
        for (u32 i = leg.first; i < leg.end; ++i)
            clusters[plan.clusters[i]] = true;
        const bool found = m_ai.graph_engine().search(graph, leg.from, leg.to, &leg_way, confined);
        for (u32 i = leg.first; i < leg.end; ++i)
            clusters[plan.clusters[i]] = false;
        if (!found)
            return false;
        whole.insert(whole.end(), leg_way.begin(), leg_way.end());
    }
    way = std::move(whole);
    return true;
}

bool CGroundSpace::search(const Nav::Query& query, xr_vector<u32>& way) const
{
    const CLevelGraph& graph = m_ai.level_graph();
    const bool valid = graph.valid_vertex_id(query.from) && graph.valid_vertex_id(query.to);
    VERIFY2(valid, make_string("from: %u, to: %u", query.from, query.to));
    if (!valid)
        return false;

    const LevelGraph::CPieces& pieces = graph.pieces();
    if ((!query.links || graph.links().empty()) && pieces.apart(query.from, query.to))
        return false;
    if (search_nodes(query, way))
        return true;
    const u32 seen = m_ai.graph_engine().algorithm().data_storage().get_visited_node_count();
    return query.visits == Nav::Query::AllowedVisits && seen >= query.visits && search_pieces(pieces, query, way);
}
