// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air of a level as a body of one size can be in it. It is kept in columns (TileStore.h); until one has come its air is
// unknown.
#pragma once

#include "AirColumn.h"
#include "TileStore.h"

#include "xrCore/_fbox.h"

#include <optional>

namespace Nav
{
// What flies, as an upright cylinder.
struct AirBody
{
    float radius;
    float half_height;

    bool operator==(const AirBody&) const = default;
};

class AirSpace
{
public:
    enum class Sight : u8
    {
        Clear,
        Blocked,
        Unknown, // as far as the air is known it is clear
    };

    // `room` is the memory for the columns, in bytes.
    AirSpace(const Fbox& level, const AirBody& body, size_t room);
    AirSpace(const AirSpace&) = delete;

    const AirBody& body() const { return m_body; }
    float voxel() const { return m_grid.voxel; } // the side of the smallest cube, in metres
    s32 size(u32 axis) const { return m_grid.size[axis]; } // in voxels

    // ---- Asked from any thread. What is unknown is asked for by asking ----

    // The voxels are counted from a corner of the level; a place in the grid is a place measured in them.
    Fvector to_grid(const Fvector& place) const;
    Fvector from_grid(const Fvector& place) const;
    s32 voxel_of(const Fvector& grid_place, u32 axis) const;

    std::optional<AirColumn::Cell> cell(const s32 (&voxel)[3]) const;
    // Whether the body can go straight from a place to a place. Round the level and over it the air is free.
    Sight look(const Fvector& from, const Fvector& to) const { return look_in_grid(to_grid(from), to_grid(to)); }
    Sight look_in_grid(const Fvector& from, const Fvector& to) const;

    struct Room
    {
        Sight sight; // Blocked: there is none near
        Fvector place; // in the grid
    };
    // Where the body can be nearest to a place: above it sooner than beside it.
    Room room_at(const Fvector& grid_place) const;

    // Grows whenever air somebody may go by has become another.
    u32 changes() const { return m_columns.changes(); }
    // Whether the air in a box of the level is still what it was when there had been so many changes.
    bool is_same(const Fbox& box, u32 since) const;

    // ---- The owner's, on the game thread ----

    void take_wanted(xr_vector<u32>& columns, const u32 most = u32(-1)) { m_columns.take_wanted(columns, most); }
    // The part of the level a column is made of.
    Fbox box_of(u32 column) const;
    void adopt(u32 column, std::unique_ptr<const AirColumn> air);
    void changed(const Fbox& box);

    // On any thread, out of the triangles in the column's box.
    std::unique_ptr<const AirColumn> make(u32 column, std::span<const AirTriangle> level) const;

    u32 known() const { return m_columns.known(); }
    size_t memory() const { return m_columns.memory(); }

private:
    // How the level is counted.
    struct Grid
    {
        float voxel;
        Fvector corner;
        std::array<s32, 3> size;

        Grid(const Fbox& level, const AirBody& body);
        u32 row() const { return u32(size[0]) / AirColumn::Side; } // columns along x
        u32 rows() const { return u32(size[2]) / AirColumn::Side; }
        Fvector corner_of(u32 column) const;
    };

    const AirBody m_body;
    const Grid m_grid;
    TileStore<std::unique_ptr<const AirColumn>> m_columns;

    // Calls `visit` for the columns a box touches while it answers true; whether it did for all.
    template <typename Visit>
    bool all_in(const Fbox& box, const Visit& visit) const;
};
} // namespace Nav
