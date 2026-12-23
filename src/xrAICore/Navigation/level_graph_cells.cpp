// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "level_graph.h"

#include <numeric>

namespace LevelGraph
{
u32 CCellIndex::build(const CLevelVertex* nodes, u32 count, u32 cells)
{
    m_nodes = nodes;
    m_order.clear();
    const auto by_cell = [nodes](u32 a, u32 b) { return nodes[a].position().xz() < nodes[b].position().xz(); };
    u32 sorted = _min(count, 1u);
    while (sorted < count && !by_cell(sorted, sorted - 1))
        ++sorted;
    if (sorted < count)
    {
        // Stable: the nodes of one cell stay in the order of their ids.
        m_order.resize(count);
        std::iota(m_order.begin(), m_order.end(), 0u);
        std::stable_sort(m_order.begin() + sorted, m_order.end(), by_cell);
        std::inplace_merge(m_order.begin(), m_order.begin() + sorted, m_order.end(), by_cell);
    }

    m_blocks.clear();
    m_blocks.resize(cells / 64 + 1);
    for (u32 place = 0; place < count; ++place)
    {
        const u32 cell = cell_at(place);
        if (cell >= cells)
            return count - place;
        Block& block = m_blocks[cell / 64];
        const u64 bit = u64(1) << (cell % 64);
        if (!block.cells)
            block.first = place;
        if (block.cells & bit)
            ++block.more;
        block.cells |= bit;
    }
    return 0;
}
} // namespace LevelGraph
