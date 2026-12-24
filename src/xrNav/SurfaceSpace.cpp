// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SurfaceSpace.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
// Metres; near the side of a node of the ground.
constexpr float FinestCell = .7f;
// In a corner of a room the surfels of both walls lie in cells next to each other, whatever the body.
constexpr float CellsOfRadius = 1.6f;
} // namespace

SurfaceSpace::SurfaceSpace(const Fbox& level, const float radius, const size_t room)
    : m_grid{level.vMin, std::max(FinestCell, CellsOfRadius * radius), radius}, m_room(room)
{
    // What the level ends with does not lie on the border of a cell.
    m_grid.corner.sub(m_grid.cell / 2.f);
    const float side = float(SurfaceTile::Side) * m_grid.cell;
    for (u32 axis = 0; axis < 3; ++axis)
        m_size[axis] = s32(std::floor((level.vMax[axis] - m_grid.corner[axis] + m_grid.cell / 2.f) / side)) + 1;
    m_tiles = std::make_unique<Tile[]>(count());
}

u32 SurfaceSpace::tile_at(const SurfaceCell& cell) const
{
    s32 at[3];
    for (u32 axis = 0; axis < 3; ++axis)
    {
        if (cell[axis] < 0 || cell[axis] >= m_size[axis] * SurfaceTile::Side)
            return None;
        at[axis] = cell[axis] / SurfaceTile::Side;
    }
    return u32((at[1] * m_size[2] + at[2]) * m_size[0] + at[0]);
}

u32 SurfaceSpace::cell_in_tile(const SurfaceCell& cell)
{
    constexpr s32 side = SurfaceTile::Side;
    return SurfaceTile::index_of({cell[0] % side, cell[1] % side, cell[2] % side});
}

SurfaceCell SurfaceSpace::first_of(const u32 tile) const
{
    const s32 at = s32(tile), row = at / m_size[0];
    return {at % m_size[0] * SurfaceTile::Side, row / m_size[2] * SurfaceTile::Side, row % m_size[2] * SurfaceTile::Side};
}

void SurfaceSpace::want(const Tile& tile) const
{
    if (!tile.being_made && !tile.wanted.exchange(true, std::memory_order_relaxed))
        m_wanted.store(true, std::memory_order_relaxed);
}

std::shared_ptr<const SurfaceTile> SurfaceSpace::tile(const u32 index) const
{
    const Tile& tile = m_tiles[index];
    tile.looked_at.store(m_time, std::memory_order_relaxed);
    if (!tile.surfaces)
        want(tile);
    return tile.surfaces;
}

bool SurfaceSpace::holds(const Fvector& place, const Fvector& up) const
{
    constexpr float even = .8f; // of the cosine
    // The surface may lie in the next cell under the place or over it.
    for (const float over : {0.f, -1.f, 1.f})
    {
        const SurfaceCell cell = m_grid.cell_of(Fvector().mad(place, up, over * m_grid.cell));
        const u32 index = tile_at(cell);
        const std::shared_ptr<const SurfaceTile> surfaces = index != None ? tile(index) : nullptr;
        if (!surfaces)
            continue;
        for (u32 facing = 0; facing < Surfel::Facings; ++facing)
        {
            const u32 found = surfaces->find(cell_in_tile(cell), facing);
            if (found == SurfaceTile::None)
                continue;
            const Surfel& surfel = surfaces->surfels()[found];
            if (surfel.normal.dotproduct(up) > even &&
                std::abs(Fvector().sub(place, surfel.position).dotproduct(surfel.normal)) < m_grid.cell / 2.f)
                return true;
        }
    }
    return false;
}

void SurfaceSpace::take_wanted(xr_vector<u32>& tiles)
{
    ++m_time;
    tiles.clear();
    if (!m_wanted.exchange(false, std::memory_order_relaxed))
        return;
    for (u32 i = 0; i < count(); ++i)
    {
        Tile& tile = m_tiles[i];
        if (tile.being_made || !tile.wanted.exchange(false, std::memory_order_relaxed))
            continue;
        tile.being_made = true;
        tiles.push_back(i);
    }
}

void SurfaceSpace::adopt(const u32 index, std::shared_ptr<const SurfaceTile> surfaces)
{
    Tile& tile = m_tiles[index];
    if (tile.surfaces)
    {
        ++m_changes;
        m_memory -= tile.surfaces->memory();
    }
    else
        m_known.push_back(index);
    m_memory += surfaces->memory();
    tile.surfaces = std::move(surfaces);
    tile.being_made = false;
    tile.dropped = false;
    // It has changed while it was being made.
    if (tile.wanted.load(std::memory_order_relaxed))
        m_wanted.store(true, std::memory_order_relaxed);
    make_room(index);
}

// All but the tile that has just come may go.
void SurfaceSpace::make_room(const u32 kept)
{
    while (m_memory > m_room && m_known.size() > 1)
    {
        const auto oldest = std::ranges::max_element(m_known, {}, [&](const u32 index) {
            return index == kept ? 0 : m_time - m_tiles[index].looked_at.load(std::memory_order_relaxed) + 1;
        });
        Tile& tile = m_tiles[*oldest];
        m_memory -= tile.surfaces->memory();
        tile.surfaces.reset();
        tile.dropped = true;
        // The level has changed there, and those who go by the old surfaces have not heard of it yet.
        if (tile.wanted.exchange(false, std::memory_order_relaxed) || tile.being_made)
            ++m_changes;
        *oldest = m_known.back();
        m_known.pop_back();
    }
}

void SurfaceSpace::changed(const Fbox& box)
{
    for (u32 i = 0; i < count(); ++i)
    {
        Tile& tile = m_tiles[i];
        if ((!tile.surfaces && !tile.being_made && !tile.dropped) || !box_of(i).intersect(box))
            continue;
        if (tile.dropped)
        {
            // It is made again when it is looked at.
            tile.dropped = false;
            ++m_changes;
        }
        if (tile.surfaces || tile.being_made)
        {
            tile.wanted.store(true, std::memory_order_relaxed);
            m_wanted.store(true, std::memory_order_relaxed);
        }
    }
}
} // namespace Nav
