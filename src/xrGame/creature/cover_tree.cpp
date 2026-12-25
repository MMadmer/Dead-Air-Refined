// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/cover_tree.h"
#include "creature/cover_point.h"

#include <algorithm>
#include <iterator>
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
    u32 lowest = u32(-1), highest = 0;
    const auto touch = [&](const u32 leaf) {
        lowest = std::min(lowest, leaf);
        highest = std::max(highest, leaf);
    };
    for (const CCoverPoint* point : removed)
    {
        const u32 leaf = leaf_of(point->position());
        const std::span<Cover> covers = covers_of(leaf);
        if (const auto it = std::ranges::find(covers, point, &Cover::point); it != covers.end())
        {
            it->point = nullptr;
            touch(leaf);
        }
    }
    xr_vector<Cover> fresh;
    fresh.reserve(added.size());
    for (CCoverPoint* point : added | std::views::reverse)
    {
        fresh.push_back({point->position(), leaf_of(point->position()), point});
        touch(fresh.back().leaf);
    }
    if (lowest > highest)
        return;
    std::ranges::stable_sort(fresh, {}, &Cover::leaf);

    // The covers stand in another order only from the first leaf touched to the last; those behind them move as they are.
    const auto begin = std::ranges::lower_bound(m_covers, lowest, {}, &Cover::leaf);
    const auto end = std::ranges::upper_bound(begin, m_covers.end(), highest, {}, &Cover::leaf);
    const size_t first = size_t(begin - m_covers.begin()), count = size_t(end - begin);
    xr_vector<Cover> touched;
    touched.reserve(fresh.size() + count);
    // Stable as well: of one leaf the fresh ones come first.
    std::ranges::merge(fresh, std::ranges::subrange(begin, end) | std::views::filter([](const Cover& cover) { return cover.point != nullptr; }),
        std::back_inserter(touched), {}, &Cover::leaf, &Cover::leaf);
    if (touched.size() > count)
        m_covers.insert(end, touched.size() - count, Cover{});
    else
        m_covers.erase(end - ptrdiff_t(count - touched.size()), end);
    std::ranges::copy(touched, m_covers.begin() + ptrdiff_t(first));

    const int leaves = 2 * (m_depth - m_cell_depth);
    u32 cell = (lowest >> leaves) + 1;
    for (size_t i = 0; i < touched.size(); ++i)
        for (const u32 its_cell = touched[i].leaf >> leaves; cell <= its_cell; ++cell)
            m_cells[cell] = u32(first + i);
    for (; cell <= highest >> leaves; ++cell)
        m_cells[cell] = u32(first + touched.size());
    if (touched.size() != count)
        for (; cell < m_cells.size(); ++cell)
            m_cells[cell] += u32(touched.size() - count);
}

CCoverPoint* CCoverTree::cover_of_vertex(const Fvector& vertex_position, u32 vertex_id)
{
    for (const Cover& cover : covers_of(leaf_of(vertex_position)))
        if (!cover.point->m_is_smart_cover && cover.point->level_vertex_id() == vertex_id)
            return cover.point;
    return nullptr;
}
