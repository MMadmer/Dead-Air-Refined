// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "game_graph.h"
#include "game_level_cross_table.h"

CGameLevelCrossTable::CGameLevelCrossTable(xr_vector<u8>&& data) : m_data(std::move(data))
{
    R_ASSERT2(m_data.size() >= sizeof(CHeader), "Cross table is corrupted!");
    ASSERT_XRAI_VERSION_MATCH(header().version(), "Cross table");
    R_ASSERT2(m_data.size() >= sizeof(CHeader) + size_t(header().level_vertex_count()) * sizeof(CCell),
        "Cross table is corrupted!");
}

CGameGraph::CGameGraph(IReader& stream, CrossTableReader read_cross_table)
    : m_read_cross_table(std::move(read_cross_table))
{
    m_header.load(&stream);
    ASSERT_XRAI_VERSION_MATCH(header().version(), "Game graph");
    const size_t size = data_size(header());
    R_ASSERT2(size <= size_t(stream.elapsed()), "Game graph is corrupted!");
    const u8* data = static_cast<const u8*>(stream.pointer());
    m_data.assign(data, data + size);
    m_nodes = reinterpret_cast<const CGameVertex*>(m_data.data());
    drop_strays();
    m_enabled.assign(header().vertex_count(), true);
}

CGameGraph::~CGameGraph() = default;

void CGameGraph::drop_strays()
{
    // The edges and the points lie behind the vertices and are only read here: broken offsets may share them.
    const u32 count = header().vertex_count();
    const size_t behind = count * sizeof(CGameVertex);
    u32 strays = 0;
    const auto hold = [&](const u32 offset, u8& number, const size_t record) {
        const size_t there = offset >= behind && offset < m_data.size() ? (m_data.size() - offset) / record : 0;
        if (number <= there)
            return;
        strays += number;
        number = 0;
    };
    for (CGameVertex& node : std::span(reinterpret_cast<CGameVertex*>(m_data.data()), count))
    {
        hold(node.dwEdgeOffset, node.tNeighbourCount, sizeof(CEdge));
        hold(node.dwPointOffset, node.tDeathPointCount, sizeof(CLevelPoint));
        const CEdge* const edges = reinterpret_cast<const CEdge*>(m_data.data() + node.dwEdgeOffset);
        const u8 inside = u8(std::find_if(edges, edges + node.tNeighbourCount,
            [count](const CEdge& edge) { return edge.vertex_id() >= count; }) - edges);
        strays += node.tNeighbourCount - inside;
        node.tNeighbourCount = inside;
    }
    if (strays)
        Msg("! The game graph: %u edges and points lead out of it and are left out", strays);
}

size_t CGameGraph::data_size(const CHeader& header)
{
    return header.vertex_count() * sizeof(CGameVertex) + header.edge_count() * sizeof(CEdge) +
        header.death_point_count() * sizeof(CLevelPoint);
}

xr_vector<u8> CGameGraph::read_cross_table(IReader& stream, const u32 level_id)
{
    CHeader header;
    header.load(&stream);
    stream.advance(data_size(header));
    // The tables stand in the order of the levels' ids, each behind its size, which counts itself.
    for (const auto& [id, level] : header.levels())
    {
        const u32 size = stream.r_u32();
        R_ASSERT2(size >= sizeof(u32) && size - sizeof(u32) <= size_t(stream.elapsed()), "Cross table is corrupted!");
        if (id == level_id)
        {
            const u8* data = static_cast<const u8*>(stream.pointer());
            return { data, data + size - sizeof(u32) };
        }
        stream.advance(size - sizeof(u32));
    }
    return {};
}

void CGameGraph::set_current_level(const u32 level_id)
{
    if (!m_current_level_cross_table || m_current_level != level_id)
    {
        m_current_level_cross_table.reset();
        m_current_level_cross_table = std::make_unique<CGameLevelCrossTable>(m_read_cross_table(level_id));
        m_current_level = level_id;
    }

    m_current_level_some_vertex_id = _GRAPH_ID(-1);
    for (_GRAPH_ID i = 0, n = header().vertex_count(); i < n; ++i)
    {
        if (level_id != vertex(i)->level_id())
            continue;

        m_current_level_some_vertex_id = i;
        break;
    }

    VERIFY(valid_vertex_id(m_current_level_some_vertex_id));
}
