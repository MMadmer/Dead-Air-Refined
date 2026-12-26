// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Simd/Kernels.h"

#include <cstddef>
#include <cstdint>

namespace effects
{
// The cells of a grid as numbers that lie one behind the other: where a cell has its numbers is the sum of what each of its
// coordinates gives, a brick and a place in it.
struct CellsAt
{
    struct Axis
    {
        std::int32_t cells;       // along it
        std::int32_t brick_shift; // the power of two of a brick's side
        std::int32_t brick;       // the numbers from a brick to the next one
        std::int32_t lane_shift;  // the power of two of the lanes from a cell to the next one
    };
    enum class Edge : unsigned char
    {
        Clamp,
        Wrap,
        Nothing,
    };

    Axis axes[3];
    Edge edge;
};

struct CellKernels
{
    // Between the eight cells round each place, which is told in cells from the corner of the grid: a column of the cells
    // begins at each of `from`. The places are read and the answers written up to seven lanes further. What has no place to go
    // to is left out. With `held` the answers are those numbers, held between the least and the greatest of the eight.
    void (*sample)(const CellsAt& at, const float* const* place, const float* const* from, const float* const* held, float* const* to, std::size_t width,
        std::size_t lanes);
    // The same cells themselves, 64 lanes of the first one behind another: where they are and their shares.
    void (*around)(const CellsAt& at, const float* const* place, std::int32_t* where, float* shares, std::size_t lanes);
};
constexpr std::size_t cells_around = 8, lanes_of_around = 64;
} // namespace effects

XR_KERNELS_TO_AVX2(effects::CellKernels, effects_cells)
