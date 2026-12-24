// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "RoadSpace.h"

#include "xrCommon/xr_hash_map.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace Nav
{
namespace
{
constexpr float Below = 1.f; // the lowest node leans, metres

// A node is looked at in squares, four by four of them, with its four edges round them: a bit each, six in a row.
constexpr s32 Squares = 4, Row = Squares + 2;

constexpr u64 square_bit(const s32 x, const s32 z) { return u64(1) << ((z + 1) * Row + x + 1); }

constexpr u64 all_squares()
{
    u64 squares = 0;
    for (s32 z = 0; z < Squares; ++z)
        for (s32 x = 0; x < Squares; ++x)
            squares |= square_bit(x, z);
    return squares;
}

// Towards -x, +z, +x, -z.
constexpr s32 ToSide[4][2]{{-1, 0}, {0, 1}, {1, 0}, {0, -1}};

constexpr u64 edge(const u32 side)
{
    u64 squares = 0;
    for (s32 i = 0; i < Squares; ++i)
        squares |= side == 0 ? square_bit(-1, i) : side == 1 ? square_bit(i, Squares) : side == 2 ? square_bit(Squares, i) : square_bit(i, -1);
    return squares;
}
constexpr u64 Edges[4]{edge(0), edge(1), edge(2), edge(3)};

// A triangle cut by upright planes: a corner more for each at most.
struct Outline
{
    std::array<Fvector, 3 + 8> corners;
    u32 count;
};

// What of it lies on the side of a plane across an axis where `sign * (it - at)` is not less than zero.
Outline cut(const Outline& outline, const u32 axis, const float at, const float sign)
{
    Outline result;
    result.count = 0;
    for (u32 i = 0; i < outline.count; ++i)
    {
        const Fvector &a = outline.corners[i], &b = outline.corners[(i + 1) % outline.count];
        const float from = sign * (a[axis] - at), to = sign * (b[axis] - at);
        if (from >= 0.f)
            result.corners[result.count++] = a;
        if ((from >= 0.f) != (to >= 0.f))
            result.corners[result.count++].lerp(a, b, from / (from - to));
    }
    return result;
}

Outline cut_to(const Outline& outline, const float x, const float z, const float side)
{
    return cut(cut(cut(cut(outline, 0, x, 1.f), 0, x + side, -1.f), 2, z, 1.f), 2, z + side, -1.f);
}
} // namespace

RoadSpace::RoadSpace(const Fbox& level, const float cell, const u32 nodes, const RoadBody& body)
    : m_body(body), m_cell(cell), m_corner{level.vMin.x, level.vMin.z}, m_lowest(level.vMin.y - Below),
      m_highest(level.vMax.y + body.height + Below), m_rooms(nodes, Unknown)
{
    const float side = float(Side) * cell;
    m_size[0] = s32((level.vMax.x - level.vMin.x + cell / 2.f) / side) + 1;
    m_size[1] = s32((level.vMax.z - level.vMin.z + cell / 2.f) / side) + 1;
    m_tiles = std::make_unique<Tile[]>(size_t(m_size[0]) * size_t(m_size[1]));
}

u32 RoadSpace::tile_at(const Fvector& place) const
{
    const auto along = [&](const float at, const s32 count) {
        return std::clamp(s32(std::floor((at / m_cell + .5f) / float(Side))), 0, count - 1);
    };
    return u32(along(place.z - m_corner.y, m_size[1]) * m_size[0] + along(place.x - m_corner.x, m_size[0]));
}

void RoadSpace::want(const Tile& tile) const
{
    if (!tile.being_made && !tile.wanted.exchange(true, std::memory_order_relaxed))
        m_wanted.store(true, std::memory_order_relaxed);
}

void RoadSpace::take_wanted(xr_vector<u32>& tiles)
{
    tiles.clear();
    if (!m_wanted.exchange(false, std::memory_order_relaxed))
        return;
    for (u32 i = 0; i < u32(m_size[0] * m_size[1]); ++i)
    {
        Tile& tile = m_tiles[i];
        if (tile.being_made || !tile.wanted.exchange(false, std::memory_order_relaxed))
            continue;
        tile.being_made = true;
        tiles.push_back(i);
    }
}

Fbox RoadSpace::box_of(const u32 tile) const
{
    // What stands in a neighbour as far away as is told apart counts too.
    const float around = Widest + m_cell, side = float(Side) * m_cell;
    const float x = m_corner.x - m_cell / 2.f + float(s32(tile) % m_size[0]) * side;
    const float z = m_corner.y - m_cell / 2.f + float(s32(tile) / m_size[0]) * side;
    return Fbox().set(x - around, m_lowest, z - around, x + side + around, m_highest, z + side + around);
}

void RoadSpace::adopt(const u32 index, const Rooms& rooms)
{
    Tile& tile = m_tiles[index];
    if (tile.known)
        ++m_changes;
    else
        ++m_known;
    for (const auto& [node, room] : rooms)
        m_rooms[node] = room;
    tile.known = true;
    tile.being_made = false;
    // It has changed while it was being made.
    if (tile.wanted.load(std::memory_order_relaxed))
        m_wanted.store(true, std::memory_order_relaxed);
}

void RoadSpace::changed(const Fbox2& box)
{
    const float around = Widest + m_cell;
    const u32 low = tile_at({box.min.x - around, 0.f, box.min.y - around});
    const u32 high = tile_at({box.max.x + around, 0.f, box.max.y + around});
    const u32 row = u32(m_size[0]);
    for (u32 z = low / row; z <= high / row; ++z)
        for (u32 x = low % row; x <= high % row; ++x)
        {
            const Tile& tile = m_tiles[z * row + x];
            if (!tile.known && !tile.being_made)
                continue;
            tile.wanted.store(true, std::memory_order_relaxed);
            m_wanted.store(true, std::memory_order_relaxed);
        }
}

RoadSpace::Rooms RoadSpace::make(
    const u32 tile, const std::span<const RoadNode> nodes, const std::span<const RoadTriangle> level) const
{
    constexpr u32 none = RoadNode::None, beyond = none - 1;
    const u32 count = u32(nodes.size());

    // The nodes by their cells, the first of a cell and the next in the same.
    const s32 margin = s32(std::ceil((Widest + m_cell) / m_cell)) + 1, side = Side + 2 * margin;
    const s32 first_x = s32(tile) % m_size[0] * Side - margin, first_z = s32(tile) / m_size[0] * Side - margin;
    const auto cell_x = [&](const float x) { return s32(std::floor((x - m_corner.x) / m_cell + .5f)) - first_x; };
    const auto cell_z = [&](const float z) { return s32(std::floor((z - m_corner.y) / m_cell + .5f)) - first_z; };
    xr_vector<u32> first(size_t(side) * size_t(side), none), next_in_cell(count, none);
    xr_flat_hash_map<u32, u32> index_of;
    index_of.reserve(count);
    for (u32 i = 0; i < count; ++i)
    {
        const s32 x = cell_x(nodes[i].place.x), z = cell_z(nodes[i].place.z);
        index_of.emplace(nodes[i].id, i);
        if (x < 0 || z < 0 || x >= side || z >= side)
            continue;
        u32& head = first[size_t(z * side + x)];
        next_in_cell[i] = head;
        head = i;
    }

    // Edges nobody drives over, and ground too steep.
    xr_vector<u64> stops(count);
    xr_vector<std::array<u32, 4>> links(count);
    for (u32 i = 0; i < count; ++i)
    {
        const RoadNode& node = nodes[i];
        if (node.normal.y < m_body.steepest)
            stops[i] = all_squares();
        for (u32 s = 0; s < 4; ++s)
        {
            links[i][s] = none;
            if (node.next[s] == none)
            {
                stops[i] |= Edges[s];
                continue;
            }
            const auto there = index_of.find(node.next[s]);
            links[i][s] = there != index_of.end() ? there->second : beyond;
            if (links[i][s] == beyond)
                continue;
            const float x = node.place.x + float(ToSide[s][0]) * m_cell / 2.f, z = node.place.z + float(ToSide[s][1]) * m_cell / 2.f;
            if (_abs(node.height(x, z) - nodes[links[i][s]].height(x, z)) > m_body.step)
                stops[i] |= Edges[s];
        }
    }

    // What stands on a node or hangs over it, as low as the body is high.
    const float square = m_cell / float(Squares);
    for (const RoadTriangle& face : level)
    {
        const auto [low_x, high_x] = std::minmax({face[0].x, face[1].x, face[2].x});
        const auto [low_y, high_y] = std::minmax({face[0].y, face[1].y, face[2].y});
        const auto [low_z, high_z] = std::minmax({face[0].z, face[1].z, face[2].z});
        const s32 from_x = std::max(cell_x(low_x), 0), to_x = std::min(cell_x(high_x), side - 1);
        const s32 from_z = std::max(cell_z(low_z), 0), to_z = std::min(cell_z(high_z), side - 1);
        const Outline whole{{face[0], face[1], face[2]}, 3};
        for (s32 z = from_z; z <= to_z; ++z)
            for (s32 x = from_x; x <= to_x; ++x)
                for (u32 i = first[size_t(z * side + x)]; i != none; i = next_in_cell[i])
                {
                    const RoadNode& node = nodes[i];
                    const float slope = (_abs(node.normal.x) + _abs(node.normal.z)) / node.normal.y * m_cell / 2.f;
                    if (high_y < node.place.y - slope + m_body.step || low_y > node.place.y + slope + m_body.height)
                        continue;
                    const float corner_x = node.place.x - m_cell / 2.f, corner_z = node.place.z - m_cell / 2.f;
                    const Outline over = cut_to(whole, corner_x, corner_z, m_cell);
                    if (!over.count)
                        continue;
                    for (s32 square_z = 0; square_z < Squares; ++square_z)
                        for (s32 square_x = 0; square_x < Squares; ++square_x)
                        {
                            const Outline part =
                                cut_to(over, corner_x + float(square_x) * square, corner_z + float(square_z) * square, square);
                            float lowest = flt_max, highest = -flt_max;
                            for (u32 k = 0; k < part.count; ++k)
                            {
                                const float above = part.corners[k].y - node.height(part.corners[k].x, part.corners[k].z);
                                lowest = std::min(lowest, above);
                                highest = std::max(highest, above);
                            }
                            if (highest > m_body.step && lowest < m_body.height)
                                stops[i] |= square_bit(square_x, square_z);
                        }
                }
    }

    // How near the nearest of them is, from node to node as they are linked: a floor above or below is another matter.
    struct Reached
    {
        u32 node;
        s32 x, z;
    };
    xr_vector<Reached> reached;
    xr_vector<u32> reached_from(count, none);
    // From the middle of a node to a square of another one so many cells away along an axis; an edge has no width.
    const auto gap = [&](const s32 cells, const s32 at) {
        const float low = float(cells) * m_cell - m_cell / 2.f + float(std::clamp(at, 0, Squares)) * square;
        const float high = at < 0 || at >= Squares ? low : low + square;
        return low > 0.f ? low : high < 0.f ? -high : 0.f;
    };
    Rooms rooms;
    rooms.reserve(size_t(Side) * size_t(Side));
    for (u32 i = 0; i < count; ++i)
    {
        const s32 x = cell_x(nodes[i].place.x) - margin, z = cell_z(nodes[i].place.z) - margin;
        if (x < 0 || z < 0 || x >= Side || z >= Side)
            continue;
        float nearest = _sqr(Widest);
        reached.assign(1, {i, 0, 0});
        reached_from[i] = i;
        for (size_t at = 0; at < reached.size(); ++at)
        {
            const Reached here = reached[at];
            const auto cells_between = [&](const s32 cells) { return std::max(float(std::abs(cells)) - .5f, 0.f) * m_cell; };
            if (_sqr(cells_between(here.x)) + _sqr(cells_between(here.z)) >= nearest)
                continue;
            for (u64 left = stops[here.node]; left; left &= left - 1)
            {
                const s32 bit = std::countr_zero(left);
                nearest = std::min(nearest, _sqr(gap(here.x, bit % Row - 1)) + _sqr(gap(here.z, bit / Row - 1)));
            }
            for (u32 s = 0; s < 4; ++s)
            {
                const u32 there = links[here.node][s];
                if (there >= beyond || reached_from[there] == i)
                    continue;
                reached_from[there] = i;
                reached.push_back({there, here.x + ToSide[s][0], here.z + ToSide[s][1]});
            }
        }
        rooms.push_back({nodes[i].id, u8(std::sqrt(nearest) * Parts)});
    }
    return rooms;
}
} // namespace Nav
