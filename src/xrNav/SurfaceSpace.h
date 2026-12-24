// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The surfaces of a level for a crawler of one size. They are made in tiles, each when somebody first looks there, and
// those nobody has looked at for the longest go when there are too many: only a little of a level is ever climbed.
// Whoever owns the space makes the tiles that are asked for and gives them to it between the questions.
#pragma once

#include "SurfaceTile.h"

#include <atomic>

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

    // Grows when surfaces that were known become others.
    u32 changes() const { return m_changes; }

    // ---- The owner's, on the game thread ----

    // The tiles somebody has asked for since. They are the owner's to make and to adopt.
    void take_wanted(xr_vector<u32>& tiles);
    // The part of the level a tile is made of.
    Fbox box_of(u32 tile) const { return surface_tile_box(m_grid, first_of(tile)); }
    void adopt(u32 tile, std::shared_ptr<const SurfaceTile> surfaces);
    // The level is another one there. The surfaces stay as they were until their tiles are made again.
    void changed(const Fbox& box);

    // On any thread, out of the triangles in the tile's box.
    std::unique_ptr<const SurfaceTile> make(const u32 tile, const std::span<const SurfaceTriangle> level) const
    {
        return make_surface_tile(m_grid, first_of(tile), level);
    }

    u32 known() const { return u32(m_known.size()); } // tiles
    size_t memory() const { return m_memory; }

private:
    struct Tile
    {
        std::shared_ptr<const SurfaceTile> surfaces;
        mutable std::atomic<u32> looked_at{};
        mutable std::atomic<bool> wanted{};
        bool being_made{};
        bool dropped{}; // somebody may still go by what was here
    };

    SurfaceGrid m_grid;
    s32 m_size[3]; // tiles
    std::unique_ptr<Tile[]> m_tiles;
    mutable std::atomic<bool> m_wanted{};
    const size_t m_room;
    size_t m_memory{};
    xr_vector<u32> m_known;
    u32 m_time{}; // grows with every round of the owner
    u32 m_changes{};

    u32 count() const { return u32(m_size[0] * m_size[1] * m_size[2]); }
    void want(const Tile& tile) const;
    void make_room(u32 kept);
};
} // namespace Nav
