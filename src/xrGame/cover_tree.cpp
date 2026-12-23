// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "cover_tree.h"
#include "cover_point.h"

#include <algorithm>
#include <ranges>

void CCoverTree::reset(const Fbox& box, float min_cell_size)
{
    m_radius = _max(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z) * .5f;
    m_center_x = (box.vMin.x + box.vMax.x) * .5f;
    m_center_z = (box.vMin.z + box.vMax.z) * .5f;
    VERIFY(m_radius > min_cell_size);
    m_depth = clampr(iFloor(log(2.f * m_radius / min_cell_size) / log(2.f) + .5f), 0, MaxDepth);
    m_cell_depth = clampr(m_depth - DepthUnderCell, 0, MaxCellDepth);
    m_covers.clear();
    m_cells.assign((size_t(1) << (2 * m_cell_depth)) + 1, 0);
}

void CCoverTree::clear()
{
    m_covers.clear();
    std::ranges::fill(m_cells, 0u);
}

u32 CCoverTree::leaf_of(const Fvector& position) const
{
    u32 path = 0;
    float center_x = m_center_x, center_z = m_center_z, half = m_radius;
    for (int depth = 0; depth < m_depth; ++depth)
    {
        half *= .5f;
        const u32 side = side_of(position, center_x, center_z);
        center_x = side & 2 ? center_x + half : center_x - half;
        center_z = side & 1 ? center_z + half : center_z - half;
        path = path * 4 + side;
    }
    return path;
}

std::span<CCoverTree::Cover> CCoverTree::covers_of(u32 leaf)
{
    const u32 cell = leaf >> (2 * (m_depth - m_cell_depth));
    const auto range = std::ranges::equal_range(m_covers.begin() + m_cells[cell], m_covers.begin() + m_cells[cell + 1], leaf, {}, &Cover::leaf);
    return {range.begin(), range.end()};
}

void CCoverTree::change(std::span<CCoverPoint* const> removed, std::span<CCoverPoint* const> added)
{
    for (const CCoverPoint* point : removed)
    {
        const std::span<Cover> covers = covers_of(leaf_of(point->position()));
        if (const auto it = std::ranges::find(covers, point, &Cover::point); it != covers.end())
            it->point = nullptr;
    }
    if (!removed.empty())
        std::erase_if(m_covers, [](const Cover& cover) { return !cover.point; });

    if (!added.empty())
    {
        xr_vector<Cover> fresh;
        fresh.reserve(added.size());
        for (CCoverPoint* point : added | std::views::reverse)
            fresh.push_back({point->position(), leaf_of(point->position()), point});
        std::ranges::stable_sort(fresh, {}, &Cover::leaf);
        xr_vector<Cover> all(fresh.size() + m_covers.size());
        // Stable as well: of one leaf the fresh ones come first.
        std::ranges::merge(fresh, m_covers, all.begin(), {}, &Cover::leaf, &Cover::leaf);
        m_covers = std::move(all);
    }

    const int leaves = 2 * (m_depth - m_cell_depth);
    u32 next = 0;
    for (u32 i = 0; i < m_covers.size(); ++i)
        for (const u32 cell = m_covers[i].leaf >> leaves; next <= cell; ++next)
            m_cells[next] = i;
    std::fill(m_cells.begin() + next, m_cells.end(), u32(m_covers.size()));
}

CCoverPoint* CCoverTree::cover_of_vertex(const Fvector& vertex_position, u32 vertex_id)
{
    for (const Cover& cover : covers_of(leaf_of(vertex_position)))
        if (!cover.point->m_is_smart_cover && cover.point->level_vertex_id() == vertex_id)
            return cover.point;
    return nullptr;
}
