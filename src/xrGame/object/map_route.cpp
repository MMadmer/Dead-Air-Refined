// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "object/map_route.h"

#include "base/ai_space.h"
#include "alife/location_manager.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/graph_engine.h"

#include <algorithm>
#include "object/GameObject.h"
#include "object/IPlayer.h"
#include "object/entity_alive.h"

const Fvector* MapRoutes::WayOut(const IPlayer& traveller, const GameGraph::_GRAPH_ID to)
{
    const CGameGraph& graph = ai().game_graph();
    const GameGraph::_GRAPH_ID from = traveller.body().ai_location().game_vertex_id();
    if (!graph.valid_vertex_id(from) || !graph.valid_vertex_id(to))
        return nullptr;

    const GameGraph::TERRAIN_VECTOR& vertex_types = traveller.locations().vertex_types();
    const auto is_same = [](const GameGraph::STerrainPlace& left, const GameGraph::STerrainPlace& right) {
        return std::ranges::equal(left.tMask, right.tMask);
    };
    if (m_access_revision != graph.access_revision() || !std::ranges::equal(m_vertex_types, vertex_types, is_same))
    {
        m_access_revision = graph.access_revision();
        m_vertex_types = vertex_types;
        m_routes.fill({});
    }

    const Route& route = Find(traveller, from, to);
    return graph.valid_vertex_id(route.last) ? &graph.vertex(route.last)->level_point() : nullptr;
}

const MapRoutes::Route& MapRoutes::Find(
    const IPlayer& traveller, const GameGraph::_GRAPH_ID from, const GameGraph::_GRAPH_ID to)
{
    const auto known =
        std::ranges::find_if(m_routes, [&](const Route& route) { return route.from == from && route.to == to; });
    if (known != m_routes.end())
        return *known;

    Route& route = m_routes[m_oldest];
    m_oldest = (m_oldest + 1) % m_routes.size();
    route = {from, to};

    const CGameGraph& graph = ai().game_graph();
    GraphEngineSpace::CGameVertexParams params(traveller.locations().vertex_types(), flt_max);
    m_path.clear();
    if (ai().graph_engine().search(graph, from, to, &m_path, params))
    {
        const auto level = graph.vertex(from)->level_id();
        const auto leave = std::find_if(
            m_path.rbegin(), m_path.rend(), [&](const u32 id) { return graph.vertex(id)->level_id() == level; });
        if (leave != m_path.rend())
            route.last = GameGraph::_GRAPH_ID(*leave);
    }
    return route;
}
