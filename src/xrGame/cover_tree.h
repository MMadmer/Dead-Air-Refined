// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The covers of a level by their places: the leaves of a quadtree over the level's square, in one array in the order of
// their paths from the root. The order a query meets covers in decides the game: of covers an evaluator finds equal the
// first one is taken. A query keeps nothing of its own here, so any thread may ask while nobody changes the tree.
#pragma once

#include <span>
#include "xrEngine/Feel_Touch.h"

class CCoverPoint;

class CCoverTree
{
public:
    struct Cover
    {
        Fvector position;
        u32 leaf; // the path to it, two bits a step
        CCoverPoint* point;
    };

private:
    // The table of cells knows where the covers of a node begin down to its depth; the nodes under a cell of it hold a
    // handful of covers and are told apart by looking at them.
    static constexpr int DepthUnderCell = 4, MaxCellDepth = 9, MaxDepth = 15;

    float m_center_x{}, m_center_z{};
    float m_radius{}; // half of the square's side
    int m_depth{}, m_cell_depth{};
    xr_vector<Cover> m_covers; // in one leaf the newest stands first
    xr_vector<u32> m_cells; // the first cover of every cell, and the end

    struct Query
    {
        const Fvector& position;
        float radius;
    };

    static u32 side_of(const Fvector& position, float center_x, float center_z)
    {
        return (position.x > center_x ? 2 : 0) | (position.z > center_z ? 1 : 0);
    }
    u32 leaf_of(const Fvector& position) const;
    std::span<Cover> covers_of(u32 leaf);

    template <typename F>
    void walk(const Query& query, F& found, u32 path, int depth, float center_x, float center_z, float half, u32 first, u32 last) const;

public:
    void reset(const Fbox& box, float min_cell_size);
    void clear();
    // Takes covers out and puts new ones in, as if one after another. A few near each other cost little, however many
    // there are.
    void change(std::span<CCoverPoint* const> removed, std::span<CCoverPoint* const> added);

    const xr_vector<Cover>& all() const { return m_covers; }
    // The cover of the node; null when it has none. Smart covers are not of nodes.
    CCoverPoint* cover_of_vertex(const Fvector& vertex_position, u32 vertex_id);

    // Calls `found` with every cover within the radius on the plan.
    template <typename F>
    void nearest(const Fvector& position, float radius, F&& found) const
    {
        walk({position, radius}, found, 0, 0, m_center_x, m_center_z, m_radius, 0, u32(m_covers.size()));
    }
};

template <typename F>
void CCoverTree::walk(const Query& query, F& found, u32 path, int depth, float center_x, float center_z, float half, u32 first, u32 last) const
{
    if (first == last)
        return;
    const Fvector& position = query.position;
    if (depth == m_depth)
    {
        for (u32 i = first; i < last; ++i)
            if (m_covers[i].position.distance_to_xz_sqr(position) <= _sqr(query.radius))
                found(m_covers[i]);
        return;
    }

    half *= .5f;
    ++depth;
    const auto child = [&](u32 side) {
        const u32 node = path * 4 + side;
        u32 begin = first, end;
        if (depth <= m_cell_depth)
        {
            const int cells = 2 * (m_cell_depth - depth);
            begin = m_cells[node << cells];
            end = m_cells[(node + 1) << cells];
        }
        else
        {
            const int leaves = 2 * (m_depth - depth);
            while (begin < last && (m_covers[begin].leaf >> leaves) < node)
                ++begin;
            for (end = begin; end < last && (m_covers[end].leaf >> leaves) == node;)
                ++end;
        }
        walk(query, found, node, depth, side & 2 ? center_x + half : center_x - half, side & 1 ? center_z + half : center_z - half, half,
            begin, end);
    };
    const float to_x = position.x - center_x, to_z = position.z - center_z;
    if (_sqr(to_z) + _sqr(to_x) < _sqr(query.radius))
    {
        for (u32 side = 0; side < 4; ++side)
            child(side);
        return;
    }
    // Its own quarter, then the ones over the borders within the radius.
    const u32 own = side_of(position, center_x, center_z);
    child(own);
    if (_abs(to_z) < query.radius)
        child(own ^ 1);
    if (_abs(to_x) < query.radius)
        child(own ^ 2);
}
