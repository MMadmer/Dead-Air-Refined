// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The surfaces of a level for a crawler of one size. They are kept in tiles (TileStore.h): only a little of a level is
// ever climbed.
#pragma once

#include "SurfaceTile.h"
#include "TileStore.h"

namespace Nav
{
class SurfaceSpace
{
public:
    static constexpr u32 None = u32(-1);

    // `room` is the memory for the tiles, in bytes.
    SurfaceSpace(const Fbox& level, float radius, size_t room);
    SurfaceSpace(const SurfaceSpace&) = delete;

    const SurfaceGrid& grid() const { return m_grid; }
    float radius() const { return m_grid.radius; }

    // ---- Asked from any thread ----

    // None beyond the level.
    u32 tile_at(const SurfaceCell& cell) const;
    // The lowest cell of a tile, and the number of a cell in its own.
    SurfaceCell first_of(u32 tile) const;
    static u32 cell_in_tile(const SurfaceCell& cell);
    // What is unknown is asked for by asking. Whoever holds a tile keeps it.
    std::shared_ptr<const SurfaceTile> tile(u32 tile) const;
    // Whether a body that stands there with this "up" has a surface under it. Where nothing is known there is none.
    bool holds(const Fvector& place, const Fvector& up) const;

    // Grows whenever surfaces somebody may go by have become others.
    u32 changes() const { return m_tiles.changes(); }
    // Whether a tile, or all in a box of the level, are still what they were when there had been so many changes.
    bool is_same(const u32 tile, const u32 since) const { return m_tiles.is_same(tile, since); }
    bool is_same(const Fbox& box, u32 since) const;

    // ---- The owner's, on the game thread ----

    void take_wanted(xr_vector<u32>& tiles, const u32 most = u32(-1)) { m_tiles.take_wanted(tiles, most); }
    // The part of the level a tile is made of.
    Fbox box_of(u32 tile) const { return surface_tile_box(m_grid, first_of(tile)); }
    void adopt(u32 tile, std::shared_ptr<const SurfaceTile> surfaces);
    void changed(const Fbox& box);

    // On any thread, out of the triangles in the tile's box.
    std::unique_ptr<const SurfaceTile> make(const u32 tile, const std::span<const SurfaceTriangle> level) const
    {
        return make_surface_tile(m_grid, first_of(tile), level);
    }

    u32 known() const { return m_tiles.known(); }
    size_t memory() const { return m_tiles.memory(); }

private:
    const SurfaceGrid m_grid;
    const std::array<s32, 3> m_size; // tiles
    TileStore<std::shared_ptr<const SurfaceTile>> m_tiles;

    // Calls `visit` for the tiles that have a cell in a box while it answers true; whether it did for all.
    template <typename Visit>
    bool all_in(const Fbox& box, const Visit& visit) const;
};
} // namespace Nav
