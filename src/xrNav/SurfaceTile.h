// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The surfaces of a level in a cube of it, as a body of one size can cling to them: floors, walls and ceilings alike.
// They are held in surfels - a place, the way the surface looks there, and the surfels next to it the body can get to.
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"
#include "xrCore/_fbox.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <memory>
#include <optional>
#include <span>

namespace Nav
{
using SurfaceTriangle = std::array<Fvector, 3>;
using SurfaceCell = std::array<s32, 3>; // of the level's grid

// configs\engine\climb_surfaces.ltx.
struct SurfaceMaking
{
    float cell, cell_by_radius, holds_even, falls_least, falls_deepest, firm;
    s32 inside_within;

    void Read(const Tuning::Section& in)
    {
        in(cell, "cell", .1f);
        in(cell_by_radius, "cell_by_radius", 0.f);
        in(holds_even, "holds_even");
        in(falls_least, "falls_least", 1.f);
        in(falls_deepest, "falls_deepest", 0.f);
        in(firm, "firm", 0.f, 1.f);
        in(inside_within, "inside_within", 1, 16);
    }
};
inline const Tuning::Table<SurfaceMaking> g_surface_making{"engine_climb_surfaces"};

// The cells all the tiles of a level are counted in, and the body: a ball that rides on the surface.
struct SurfaceGrid
{
    Fvector corner;
    float cell; // metres
    float radius;

    SurfaceCell cell_of(const Fvector& place) const;
};

struct Surfel
{
    // The axis the surface looks along more than along the others, twice, and one more when it looks to its lower end.
    static constexpr u32 Facings = 6;
    static constexpr u32 Up = 2;

    Fvector position;
    Fvector normal;
    float fall; // from the middle of the body straight down to what it falls on; less than zero when it cannot fall
    u32 first_link;
    u32 first_bend;
    u16 cell; // of the tile
    u8 facing;
    u8 links;
};

// The body gets there straight, or over a place between: an edge, a step.
struct SurfaceLink
{
    u8 target;
    bool bent;
};

class SurfaceTile
{
public:
    static constexpr s32 Side = 32; // cells
    static constexpr u32 None = u32(-1);

    struct Target
    {
        SurfaceCell cell; // counted from the tile's corner; it may lie beyond the tile
        u32 facing;
    };

    // The surfels in the order of their cells and facings, the links and the bends in the order of the surfels.
    SurfaceTile(xr_vector<Surfel> surfels, xr_vector<SurfaceLink> links, xr_vector<Fvector> bends);

    std::span<const Surfel> surfels() const { return m_surfels; }
    std::span<const SurfaceLink> links_of(const Surfel& surfel) const { return {m_links.data() + surfel.first_link, surfel.links}; }
    static Target target_of(const Surfel& surfel, SurfaceLink link);
    // Where a bent link of a surfel bends.
    const Fvector& bend_of(const Surfel& surfel, u32 link) const;
    // The surfel of a cell that looks a way, or None.
    u32 find(u32 cell, u32 facing) const;

    static u32 index_of(const SurfaceCell& cell) { return u32(cell[1] * Side * Side + cell[2] * Side + cell[0]); }
    static SurfaceCell cell_at(u32 index);

    size_t memory() const;

private:
    xr_vector<Surfel> m_surfels;
    xr_vector<SurfaceLink> m_links;
    xr_vector<Fvector> m_bends;
    xr_vector<u16> m_rows; // the first surfel of every row of cells along x, and their count
};

// The part of the level a tile is made of; `first` is its lowest cell.
Fbox surface_tile_box(const SurfaceGrid& grid, const SurfaceCell& first);
// Out of the triangles in that box, on any thread. Two tiles with a border in common agree on what is on both its sides.
std::unique_ptr<const SurfaceTile> make_surface_tile(
    const SurfaceGrid& grid, const SurfaceCell& first, std::span<const SurfaceTriangle> level);
} // namespace Nav
