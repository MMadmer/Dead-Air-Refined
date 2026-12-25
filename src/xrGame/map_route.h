// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrAICore/Navigation/game_graph_space.h"

#include <array>
#include "xrEngine/Feel_Touch.h"

class CActor;

class IPlayer;

// Where the way to another level leaves this one. A way is searched for once and kept until somebody opens or closes a
// vertex of the game graph, or the traveller may go other ways than before.
class MapRoutes
{
public:
    // The last point of the way that is still on the traveller's level; nothing when there is no way.
    const Fvector* WayOut(const IPlayer& traveller, GameGraph::_GRAPH_ID to);

private:
    struct Route
    {
        GameGraph::_GRAPH_ID from{GameGraph::_GRAPH_ID(-1)};
        GameGraph::_GRAPH_ID to{GameGraph::_GRAPH_ID(-1)};
        GameGraph::_GRAPH_ID last{GameGraph::_GRAPH_ID(-1)};
    };

    const Route& Find(const IPlayer& traveller, GameGraph::_GRAPH_ID from, GameGraph::_GRAPH_ID to);

    std::array<Route, 16> m_routes;
    size_t m_oldest{};
    GameGraph::TERRAIN_VECTOR m_vertex_types; // the vertices the traveller may cross
    u32 m_access_revision{};
    xr_vector<u32> m_path;
};
