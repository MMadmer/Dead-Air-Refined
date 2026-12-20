// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The nodes of a level with a voxel terrain (docs/dead-air/VOXEL_TERRAIN.md, "The AI map"): they follow the ground in
// place. Vertex ids, the order of the array and the cross table stay what level.ai made them; a cell nobody can stand
// in keeps its node as a spare without links.

#include "pch.hpp"
#include "level_graph.h"

void CLevelGraph::set_vertex_ground(u32 id, float y, const Fvector& normal)
{
    VERIFY(m_spares && valid_vertex_id(id));
    NodeCompressed& node = m_nodes->begin()[id];
    int packed = iFloor(65535.f * (y - header().box().vMin.y) / header().factor_y() + EPS_S);
    clamp(packed, 0, 65535);
    node.p.y(u16(packed));
    node.plane = pvCompress(normal);
}

void CLevelGraph::set_vertex_link(u32 id, u32 side, u32 to)
{
    VERIFY(m_spares && valid_vertex_id(id) && side < 4);
    NodeCompressed& node = m_nodes->begin()[id];
    node.link(u8(side), valid_vertex_id(to) ? to : NodeCompressed::LINK_MASK);
}

void CLevelGraph::set_vertex_cover(u32 id, const u8 (&high)[4], const u8 (&low)[4])
{
    VERIFY(m_spares && valid_vertex_id(id));
    NodeCompressed& node = m_nodes->begin()[id];
    node.high = {high[0], high[1], high[2], high[3]};
    node.low = {low[0], low[1], low[2], low[3]};
}

std::pair<u32, u32> CLevelGraph::cell_vertices(int x, int z) const
{
    if (x < 0 || z < 0 || x >= int(m_column_length) || z >= int(m_row_length))
        return {0, 0};
    const CLevelVertex* const nodes = m_nodes->begin();
    const CLevelVertex *first = nodes, *last = nodes + header().vertex_count();
    if (!m_vertex_column_offsets.empty())
    {
        if (size_t(x) + 1 >= m_vertex_column_offsets.size())
            return {0, 0};
        last = nodes + m_vertex_column_offsets[x + 1];
        first = nodes + m_vertex_column_offsets[x];
    }
    const u32 xz = u32(x) * m_row_length + u32(z);
    first = std::partition_point(first, last, [xz](const CLevelVertex& v) { return v.position().xz() < xz; });
    const CLevelVertex* end = first;
    while (end != last && end->position().xz() == xz)
        ++end;
    return {u32(first - nodes), u32(end - nodes)};
}
