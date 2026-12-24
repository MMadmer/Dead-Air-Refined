// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air of a level as a body of one size can be in it. It is made in columns, each when somebody first looks there, so
// that a level nobody flies over costs nothing. Whoever owns the space makes the columns that are asked for and gives them
// to it between the questions; until one has come its air is unknown.
#pragma once

#include "AirColumn.h"

#include <atomic>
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

    AirSpace(const Fbox& level, const AirBody& body);
    AirSpace(const AirSpace&) = delete;

    const AirBody& body() const { return m_body; }
    float voxel() const { return m_voxel; } // the side of the smallest cube, in metres
    s32 size(u32 axis) const { return m_size[axis]; } // in voxels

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

    // Grows when air that was known becomes another.
    u32 changes() const { return m_changes; }

    // ---- The owner's, on the game thread ----

    // The columns somebody has asked for since. They are the owner's to make and to adopt.
    void take_wanted(xr_vector<u32>& columns);
    // The part of the level a column is made of.
    Fbox box_of(u32 column) const;
    void adopt(u32 column, std::unique_ptr<const AirColumn> air);
    // The level is another one there. The air stays as it was until its columns are made again.
    void changed(const Fbox& box);

    // On any thread, out of the triangles in the column's box.
    std::unique_ptr<const AirColumn> make(u32 column, std::span<const AirTriangle> level) const;

    u32 known() const { return m_known; } // columns
    size_t memory() const;

private:
    struct Column
    {
        std::unique_ptr<const AirColumn> air;
        mutable std::atomic<bool> wanted{};
        bool being_made{};
    };

    const AirBody m_body;
    float m_voxel;
    Fvector m_corner;
    s32 m_size[3];
    u32 m_row; // columns along x
    u32 m_count;
    std::unique_ptr<Column[]> m_columns;
    mutable std::atomic<bool> m_wanted{};
    u32 m_known{};
    u32 m_changes{};

    void want(const Column& column) const;
};
} // namespace Nav
