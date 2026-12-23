// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which nodes stand in a cell of a level's grid. A node's id is its place in the array, which saves, scripts and the
// cross table keep, so nodes a module adds stand after the level's own: the array itself is in the order of its cells
// only as long as nobody adds to it.
#pragma once

#include "Common/LevelStructure.hpp"
#include "xrAICore/Navigation/level_graph_space.h"

#include <algorithm>
#include <bit>

namespace LevelGraph
{
// The nodes of one cell, by their ids in ascending order: one for every floor.
class CCellVertices
{
    const u32* m_order{};
    u32 m_first{}, m_last{};

public:
    class const_iterator
    {
        const u32* m_order;
        u32 m_place;

    public:
        const_iterator(const u32* order, u32 place) : m_order(order), m_place(place) {}
        u32 operator*() const { return m_order ? m_order[m_place] : m_place; }
        const_iterator& operator++() { return ++m_place, *this; }
        bool operator==(const const_iterator& other) const { return m_place == other.m_place; }
    };

    CCellVertices() = default;
    CCellVertices(const u32* order, u32 first, u32 last) : m_order(order), m_first(first), m_last(last) {}
    const_iterator begin() const { return {m_order, m_first}; }
    const_iterator end() const { return {m_order, m_last}; }
    bool empty() const { return m_first == m_last; }
};

// A cell is x * row length + z, as a node's position is packed. A node may move up and down after the build, never to
// another cell.
class CCellIndex
{
    // 64 cells in a row
    struct Block
    {
        u64 cells{}; // those that have nodes
        u32 first{}; // the place of the first node in the order of the cells
        u32 more{}; // the nodes beside the first one of every cell
    };

    const CLevelVertex* m_nodes{};
    xr_vector<Block> m_blocks;
    xr_vector<u32> m_order; // the ids in the order of their cells; empty when that is the order of the array

    u32 cell_at(u32 place) const { return m_nodes[m_order.empty() ? place : m_order[place]].position().xz(); }

public:
    static constexpr u32 None = u32(-1);

    // Returns how many nodes lie in no cell of the grid: nothing can find them.
    u32 build(const CLevelVertex* nodes, u32 count, u32 cells);

    CCellVertices vertices(u32 cell) const
    {
        const Block& block = m_blocks[cell / 64];
        const u64 bit = u64(1) << (cell % 64);
        if (!(block.cells & bit))
            return {};
        u32 first = block.first + u32(std::popcount(block.cells & (bit - 1)));
        u32 last = first + 1;
        if (block.more)
        {
            while (cell_at(first) != cell)
                ++first;
            const u32 end = block.first + u32(std::popcount(block.cells)) + block.more;
            for (last = first + 1; last < end && cell_at(last) == cell;)
                ++last;
        }
        return {m_order.empty() ? nullptr : m_order.data(), first, last};
    }

    // The first cell of [cell, last] that has nodes.
    u32 next(u32 cell, u32 last) const
    {
        if (cell > last)
            return None;
        u32 index = cell / 64;
        u64 cells = m_blocks[index].cells & (~u64(0) << (cell % 64));
        while (!cells)
        {
            if (++index > last / 64)
                return None;
            cells = m_blocks[index].cells;
        }
        const u32 found = index * 64 + u32(std::countr_zero(cells));
        return found <= last ? found : None;
    }

    // The last cell of [first, cell] that has nodes.
    u32 previous(u32 cell, u32 first) const
    {
        if (cell < first)
            return None;
        u32 index = cell / 64;
        u64 cells = m_blocks[index].cells & (~u64(0) >> (63 - cell % 64));
        while (!cells)
        {
            if (index-- == first / 64)
                return None;
            cells = m_blocks[index].cells;
        }
        const u32 found = index * 64 + 63 - u32(std::countl_zero(cells));
        return found >= first ? found : None;
    }
};
} // namespace LevelGraph
