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

SurfaceGrid surface_grid(const Fbox& level, const float radius)
{
    SurfaceGrid grid{level.vMin, std::max(FinestCell, CellsOfRadius * radius), radius};
    // What the level ends with does not lie on the border of a cell.
    grid.corner.sub(grid.cell / 2.f);
    return grid;
}

std::array<s32, 3> surface_tiles(const Fbox& level, const SurfaceGrid& grid)
{
    const float side = float(SurfaceTile::Side) * grid.cell;
    std::array<s32, 3> size;
    for (u32 axis = 0; axis < 3; ++axis)
        size[axis] = s32(std::floor((level.vMax[axis] - grid.corner[axis] + grid.cell / 2.f) / side)) + 1;
    return size;
}
} // namespace

SurfaceSpace::SurfaceSpace(const Fbox& level, const float radius, const size_t room)
    : m_grid(surface_grid(level, radius)), m_size(surface_tiles(level, m_grid)), m_tiles(u32(m_size[0] * m_size[1] * m_size[2]), room)
{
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

std::shared_ptr<const SurfaceTile> SurfaceSpace::tile(const u32 index) const
{
    const std::shared_ptr<const SurfaceTile>* tile = m_tiles.look(index);
    return tile ? *tile : nullptr;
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

void SurfaceSpace::adopt(const u32 tile, std::shared_ptr<const SurfaceTile> surfaces)
{
    const size_t memory = surfaces->memory();
    m_tiles.adopt(tile, std::move(surfaces), memory);
}

template <typename Visit>
bool SurfaceSpace::all_in(const Fbox& box, const Visit& visit) const
{
    const auto tile_of = [&](const float place, const u32 axis) {
        const float side = float(SurfaceTile::Side) * m_grid.cell;
        return s32(std::clamp(std::floor((place - m_grid.corner[axis]) / side), 0.f, float(m_size[axis] - 1)));
    };
    std::array<s32, 3> low, high;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        low[axis] = tile_of(box.vMin[axis], axis);
        high[axis] = tile_of(box.vMax[axis], axis);
    }
    for (s32 y = low[1]; y <= high[1]; ++y)
        for (s32 z = low[2]; z <= high[2]; ++z)
            for (s32 x = low[0]; x <= high[0]; ++x)
                if (!visit(u32((y * m_size[2] + z) * m_size[0] + x)))
                    return false;
    return true;
}

bool SurfaceSpace::is_same(const Fbox& box, const u32 since) const
{
    return all_in(box, [&](const u32 tile) { return m_tiles.is_same(tile, since); });
}

void SurfaceSpace::changed(const Fbox& box)
{
    // A tile is made of more than what lies in it, and the most of that below.
    Fbox reached = box;
    reached.grow(m_grid.corner.x - box_of(0).vMin.x);
    reached.vMax.y += FallReach;
    all_in(reached, [&](const u32 tile) {
        if (box_of(tile).intersect(box))
            m_tiles.changed(tile);
        return true;
    });
}
} // namespace Nav
