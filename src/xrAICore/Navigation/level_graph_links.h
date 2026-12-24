// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ways from node to node that are no step to a neighbour: a jump, a ladder, a door. They stand beside the graph, and only
// a search that names their kinds (SLinkedPath) goes by them.
#pragma once

#include "xrCore/XMS/xms_level_things.h"

#include <algorithm>
#include <span>

namespace LevelGraph
{
using ELink = XMS::ELevelLink;

struct SLink
{
    u32 from;
    u32 to;
    float cost; // the metres of walking it is worth
    ELink kind;
};

// The kinds a search may go by.
constexpr u32 link_mask(ELink kind) { return 1u << u32(kind); }
// The kinds a creature's section names, words with commas between them.
u32 link_mask(const CInifile& config, pcstr section, pcstr line);

class CLinks
{
    static constexpr u32 NodesInBit = 64;

    xr_vector<SLink> m_links; // by the node they lead from
    xr_vector<u64> m_marks; // a bit for 64 nodes in a row: a link leads from one of them

    bool marked(u32 vertex_id) const { return m_marks[vertex_id / NodesInBit / 64] >> (vertex_id / NodesInBit % 64) & 1; }

public:
    void build(xr_vector<SLink> links, u32 vertex_count);
    bool empty() const { return m_links.empty(); }
    std::span<const SLink> all() const { return m_links; }

    // The links that lead from the node.
    std::span<const SLink> from(u32 vertex_id) const
    {
        if (m_links.empty() || !marked(vertex_id))
            return {};
        const auto range = std::ranges::equal_range(m_links, vertex_id, {}, &SLink::from);
        return {range.begin(), range.end()};
    }

    // What takes a path from a node to one that is no neighbour of it: the cheapest link of the kinds the search went by.
    const SLink* between(u32 from_vertex_id, u32 to_vertex_id, u32 mask) const;
};
} // namespace LevelGraph
