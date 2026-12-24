// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirColumn.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>

namespace Nav
{
namespace
{
constexpr u64 AllChildren = ~u64(0);

// How far around a child the others are like it: over the whole cube, over its octant or not at all. `others` are the
// children that are not.
u32 likeness(const u64 others, const u32 child)
{
    // The children of an octant; the upper bits of x, z and y are its place.
    constexpr u64 octant = 0x00330033;
    return !others ? 4 : !(others & octant << (child & 0b101010)) ? 2 : 1;
}

std::optional<AirColumn::Cell> whole_cell(const u64 any, const u64 full, const u32 child, const u32 size)
{
    if (!(any >> child & 1))
        return AirColumn::Cell{likeness(any, child) * size, false};
    if (full >> child & 1)
        return AirColumn::Cell{likeness(~full, child) * size, true};
    return std::nullopt;
}
} // namespace

AirColumn::AirColumn(const std::span<const u64> rows)
{
    const auto leaf_of = [rows](const u32 x, const u32 y, const u32 z) {
        u64 voxels = 0;
        for (u32 row = 0; row < 16; ++row)
            voxels |= (rows[(y + row / 4) * Side + z + row % 4] >> x & 15) << row * 4;
        return voxels;
    };

    for (u32 bottom = 0; bottom < rows.size() / Side; bottom += Side)
    {
        Node block{.first = u32(m_parts.size())};
        for (u32 part = 0; part < 64; ++part)
        {
            const u32 x = (part & 3) * 16, z = (part >> 2 & 3) * 16, y = bottom + (part >> 4) * 16;
            Node inner{.first = u32(m_leaves.size())};
            for (u32 leaf = 0; leaf < 64; ++leaf)
            {
                const u64 voxels = leaf_of(x + (leaf & 3) * 4, y + (leaf >> 4) * 4, z + (leaf >> 2 & 3) * 4);
                if (voxels)
                    inner.any |= u64(1) << leaf;
                if (voxels == AllChildren)
                    inner.full |= u64(1) << leaf;
                else if (voxels)
                    m_leaves.push_back(voxels);
            }
            if (inner.any)
                block.any |= u64(1) << part;
            if (inner.full == AllChildren)
                block.full |= u64(1) << part;
            else if (inner.any)
                m_parts.push_back(inner);
        }
        m_blocks.push_back(block);
    }
    m_parts.shrink_to_fit();
    m_leaves.shrink_to_fit();
}

AirColumn::Cell AirColumn::cell(const u32 x, const u32 y, const u32 z) const
{
    const auto child_at = [&](const u32 shift) { return (x >> shift & 3) | (z >> shift & 3) << 2 | (y >> shift & 3) << 4; };
    const auto place_of = [](const Node& node, const u32 child) {
        return node.first + u32(std::popcount(node.any & ~node.full & ((u64(1) << child) - 1)));
    };

    const Node& block = m_blocks[y / Side];
    const u32 part = child_at(4);
    if (const std::optional<Cell> whole = whole_cell(block.any, block.full, part, 16))
        return *whole;

    const Node& inner = m_parts[place_of(block, part)];
    const u32 leaf = child_at(2);
    if (const std::optional<Cell> whole = whole_cell(inner.any, inner.full, leaf, 4))
        return *whole;

    const u64 voxels = m_leaves[place_of(inner, leaf)];
    return *whole_cell(voxels, voxels, child_at(0), 1);
}

size_t AirColumn::memory() const
{
    return sizeof(*this) + (m_blocks.capacity() + m_parts.capacity()) * sizeof(Node) + m_leaves.capacity() * sizeof(u64);
}

AirCast::AirCast(const u32 height, const Fvector& half_body)
    : m_height(s32(height)), m_half(half_body), m_rows(size_t(height) * AirColumn::Side)
{
}

// The test of a triangle against a box of Schwarz and Seidel (2010): the box meets the triangle's plane, and in each of the
// three projections it lies on the inner side of every edge. The voxels are gone over along the plane, so that a large
// triangle costs its area and not its box.
void AirCast::add(const AirTriangle& corners)
{
    const std::array edges{Fvector().sub(corners[1], corners[0]), Fvector().sub(corners[2], corners[1]),
        Fvector().sub(corners[0], corners[2])};
    const Fvector normal = Fvector().crossproduct(edges[0], edges[1]);
    const u32 depth = _abs(normal.x) > _abs(normal.y) ? (_abs(normal.x) > _abs(normal.z) ? 0 : 2) :
                                                        (_abs(normal.y) > _abs(normal.z) ? 1 : 2);
    // One without an area adds nothing to its neighbours.
    if (_abs(normal[depth]) < 1e-9f)
        return;

    constexpr float slack = 1e-3f; // for the rounding of the numbers
    const Fvector half{m_half.x + slack, m_half.y + slack, m_half.z + slack};
    const s32 size[3]{s32(AirColumn::Side), m_height, s32(AirColumn::Side)};
    s32 first[3], last[3];
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const auto [low, high] = std::minmax({corners[0][axis], corners[1][axis], corners[2][axis]});
        first[axis] = std::max(0, s32(std::ceil(low - .5f - half[axis])));
        last[axis] = std::min(size[axis] - 1, s32(std::floor(high - .5f + half[axis])));
        if (first[axis] > last[axis])
            return;
    }

    // An edge in the projection along an axis: the side of it a point is on, less what the box reaches.
    struct Side
    {
        float u, v, rest;
    };
    Side sides[3][3];
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const u32 u = (axis + 1) % 3, v = (axis + 2) % 3;
        const float turn = normal[axis] < 0.f ? -1.f : 1.f;
        for (u32 edge = 0; edge < 3; ++edge)
        {
            Side& side = sides[axis][edge];
            side.u = -edges[edge][v] * turn;
            side.v = edges[edge][u] * turn;
            side.rest = _abs(side.u) * half[u] + _abs(side.v) * half[v] - side.u * corners[edge][u] - side.v * corners[edge][v];
        }
    }
    const auto touches = [&](const u32 axis, const Fvector& centre) {
        const float u = centre[(axis + 1) % 3], v = centre[(axis + 2) % 3];
        return std::ranges::all_of(sides[axis], [&](const Side& side) { return side.u * u + side.v * v + side.rest >= 0.f; });
    };

    const u32 u = (depth + 1) % 3, v = (depth + 2) % 3;
    const float slope_u = -normal[u] / normal[depth], slope_v = -normal[v] / normal[depth];
    const float reach = _abs(slope_u) * half[u] + _abs(slope_v) * half[v] + half[depth];
    s32 at[3];
    Fvector centre;
    for (at[v] = first[v]; at[v] <= last[v]; ++at[v])
        for (at[u] = first[u]; at[u] <= last[u]; ++at[u])
        {
            centre[u] = float(at[u]) + .5f;
            centre[v] = float(at[v]) + .5f;
            if (!touches(depth, centre))
                continue;
            const float plane = corners[0][depth] + slope_u * (centre[u] - corners[0][u]) + slope_v * (centre[v] - corners[0][v]);
            const s32 end = std::min(last[depth], s32(std::floor(plane - .5f + reach)));
            for (at[depth] = std::max(first[depth], s32(std::ceil(plane - .5f - reach))); at[depth] <= end; ++at[depth])
            {
                centre[depth] = float(at[depth]) + .5f;
                if (touches(u, centre) && touches(v, centre))
                    m_rows[size_t(at[1]) * AirColumn::Side + at[2]] |= u64(1) << at[0];
            }
        }
}

std::unique_ptr<const AirColumn> AirCast::finish()
{
    // Nothing flies under the ground: what lies below the lowest solid voxel is solid as well.
    for (u32 z = 0; z < AirColumn::Side; ++z)
    {
        u64 grounded = 0;
        for (size_t row = z; row < m_rows.size(); row += AirColumn::Side)
            grounded |= m_rows[row];
        u64 above = 0;
        for (size_t row = z; row < m_rows.size() && above != grounded; row += AirColumn::Side)
        {
            above |= m_rows[row];
            m_rows[row] |= grounded & ~above;
        }
    }
    return std::make_unique<const AirColumn>(m_rows);
}
} // namespace Nav
