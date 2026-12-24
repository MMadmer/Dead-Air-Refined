////////////////////////////////////////////////////////////////////////////
//	Module 		: game_graph.h
//	Created 	: 18.02.2003
//  Modified 	: 13.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Game graph class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrAICore/Navigation/game_graph_space.h"
#include "xrAICore/Navigation/game_level_cross_table.h"

#include "xrScriptEngine/ScriptExporter.hpp"

// The graph of the game's levels: its vertices with what hangs on them. The cross table - every node of a level's AI map to
// its game vertex - is the current level's alone, read when the level is set: those of the whole game take eighty megabytes.
class CGameGraph
{
public:
    using _GRAPH_ID = GameGraph::_GRAPH_ID;
    using _LEVEL_ID = GameGraph::_LEVEL_ID;
    using _LOCATION_ID = GameGraph::_LOCATION_ID;
    using SLevel = GameGraph::SLevel;
    using CEdge = GameGraph::CEdge;
    using CGameVertex = GameGraph::CGameVertex;
    using CHeader = GameGraph::CHeader;
    using CLevelPoint = GameGraph::CLevelPoint;

public:
    using const_iterator = const CEdge*;
    using const_spawn_iterator = const CLevelPoint*;
    using LEVEL_POINT_VECTOR = xr_vector<CLevelPoint>;
    using ENABLED = xr_vector<bool>;
    // The cross table of a level: its header and its cells.
    using CrossTableReader = std::function<xr_vector<u8>(u32 level_id)>;

private:
    CHeader m_header;
    xr_vector<u8> m_data; // the vertices, their edges and their points as compiled: an offset counts from the first vertex
    const CGameVertex* m_nodes;
    mutable ENABLED m_enabled;
    mutable u32 m_access_revision{};
    _GRAPH_ID m_current_level_some_vertex_id{ _GRAPH_ID(-1) };

    CrossTableReader m_read_cross_table;
    std::unique_ptr<CGameLevelCrossTable> m_current_level_cross_table;
    u32 m_current_level{};

    static size_t data_size(const CHeader& header);
    // Leaves out the edges and the points a broken graph has outside itself.
    void drop_strays();

public:
    CGameGraph(IReader& stream, CrossTableReader read_cross_table);
    // The cross table of a level out of a compiled graph; empty when the graph has no such level.
    static xr_vector<u8> read_cross_table(IReader& stream, u32 level_id);
    // null until a level is set
    const CGameLevelCrossTable* get_cross_table() const { return m_current_level_cross_table.get(); }
    IC const CGameLevelCrossTable& cross_table() const;

public:
    ~CGameGraph();
    IC const CHeader& header() const;
    IC bool mask(const svector<_LOCATION_ID, GameGraph::LOCATION_TYPE_COUNT>& M,
        const _LOCATION_ID E[GameGraph::LOCATION_TYPE_COUNT]) const;
    IC bool mask(const _LOCATION_ID M[GameGraph::LOCATION_TYPE_COUNT],
        const _LOCATION_ID E[GameGraph::LOCATION_TYPE_COUNT]) const;
    IC float distance(const _GRAPH_ID tGraphID0, const _GRAPH_ID tGraphID1) const;
    IC bool accessible(u32 vertex_id) const;
    IC void accessible(u32 vertex_id, bool value) const;
    // Another number after every vertex that was opened or closed.
    u32 access_revision() const { return m_access_revision; }
    IC bool valid_vertex_id(u32 vertex_id) const;
    IC void begin(u32 vertex_id, const_iterator& start, const_iterator& end) const;
    IC void begin_spawn(u32 vertex_id, const_spawn_iterator& start, const_spawn_iterator& end) const;
    IC const _GRAPH_ID& value(u32 vertex_id, const_iterator& i) const;
    IC const float& edge_weight(const_iterator i) const;
    IC const CGameVertex* vertex(u32 vertex_id) const;
    IC void set_invalid_vertex(_GRAPH_ID& vertex_id) const;
    IC _GRAPH_ID vertex_id(const CGameVertex* vertex) const;
    void set_current_level(u32 level_id);
    IC const _GRAPH_ID& current_level_vertex() const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "xrAICore/Navigation/game_graph_inline.h"
