// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air over a square of a level: which of its voxels a body can be in. A tree of cubes with 64 children each - blocks
// of 64 voxels, parts of 16, leaves of 4 with a bit a voxel - where what is all free or all solid has no children.
#pragma once

#include "AirCast.h"

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <memory>
#include <span>

namespace Nav
{
class AirColumn
{
public:
    static constexpr u32 Side = 64; // voxels

    struct Cell
    {
        u32 size; // in voxels; its place is a multiple of it
        bool solid;
    };

    // The voxels of the column from the ground up, a bit for an x; a row is `y * Side + z`.
    explicit AirColumn(std::span<const u64> rows);

    // The greatest cube around a voxel that is all of one kind.
    Cell cell(u32 x, u32 y, u32 z) const;

    size_t memory() const;

private:
    struct Node
    {
        u64 any{}; // the children that are not free
        u64 full{}; // those that are solid
        u32 first{}; // the first child that is neither; the others follow it in their order
    };

    xr_vector<Node> m_blocks;
    xr_vector<Node> m_parts;
    xr_vector<u64> m_leaves;
};

using AirTriangle = std::array<Fvector, 3>;

// Makes a column out of triangles. A voxel is solid when the body in its middle touches one of them.
class AirCast
{
public:
    // The height and half the body, in voxels; where the triangles' places have the corner of the column, and how long a
    // voxel is there.
    AirCast(u32 height, const Fvector& half_body, const Fvector& corner = {}, float voxel = 1.f);

    void add(std::span<const AirTriangle> triangles);
    void add(const AirTriangle& corners) { add(std::span(&corners, 1)); }
    std::unique_ptr<const AirColumn> finish();

private:
    const AirCastGrid m_grid;
    xr_vector<u64> m_rows;
};
} // namespace Nav
