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
    m_pieces.change(id);
}

void CLevelGraph::set_vertex_cover(u32 id, const u8 (&high)[4], const u8 (&low)[4])
{
    VERIFY(m_spares && valid_vertex_id(id));
    NodeCompressed& node = m_nodes->begin()[id];
    node.high = {high[0], high[1], high[2], high[3]};
    node.low = {low[0], low[1], low[2], low[3]};
}
