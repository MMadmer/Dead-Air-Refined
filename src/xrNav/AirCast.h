// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Triangles into the voxels of a column of air. AirColumn.h has it for the rest of the engine: AirCast.

#include <cstddef>
#include <cstdint>

#include "xrCore/Simd/Kernels.h"

namespace Nav
{
struct AirCastGrid
{
    static constexpr std::int32_t SIDE = 64; // voxels along x and z
    static constexpr std::int32_t HIGHEST = 1024;

    float corner[3]; // where the column begins, in the level
    float voxel; // the side of one, metres
    float half[3]; // of the body, in voxels
    std::int32_t height; // in voxels, HIGHEST at most
};
} // namespace Nav

struct AirCastKernels
{
    // Adds the voxels the triangles touch, nine numbers each, to the rows of the column: a bit for an x, a row is
    // `y * SIDE + z`.
    void (*add)(const float* triangles, std::size_t count, const Nav::AirCastGrid& grid, std::uint64_t* rows);
};
XR_KERNELS_TO_AVX2(AirCastKernels, air_cast)
