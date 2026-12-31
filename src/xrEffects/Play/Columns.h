// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is done with the columns of a page besides running programs. (Included by its kernels: it defines no function.)
#pragma once

#include "xrCore/Simd/Kernels.h"

#include <cstddef>
#include <cstdint>

namespace effects
{
// Four bytes of a record that goes to the video card, and the columns they are made of.
struct Cell
{
    enum What : unsigned char
    {
        Nothing,
        Whole,  // the number as it is
        Halves, // two numbers of half precision, the first in the lower bits
        Given,  // the same for all rows of a call
    };
    static constexpr unsigned char none = 255;

    What what = Nothing;
    unsigned char first = none, second = none;
};
constexpr std::size_t cells_in_record = 16;

struct ColumnKernels
{
    // Widens a box (the least x, y, z, then the greatest) by the points of the lanes.
    void (*widen)(const float* x, const float* y, const float* z, std::size_t lanes, float* box);
    // For each of the points a bit for every one of 64 lanes at the most whose point is no farther from it. Both are given as their
    // columns of x, y, z.
    void (*reached)(const float* const* from, std::size_t points, const float* const* columns, std::size_t lanes, float distance, std::uint64_t* found);
    // The greatest of the numbers, whatever their signs, and of what is given.
    float (*greatest)(const float* column, std::size_t lanes, float than);
    // first, first + every, ... ; up to seven numbers more are written.
    void (*ramp)(float* to, float first, float every, std::size_t lanes);
    // Columns become records of so many cells (four times some), one behind the other; up to seven records more are written.
    void (*pack)(const float* columns, std::size_t stride, std::size_t lanes, const Cell* cells, std::size_t count, std::uint32_t given, std::uint32_t* records);
    // How far the points lie along a way, as numbers that sort the farthest first.
    void (*depths)(const float* x, const float* y, const float* z, std::size_t lanes, const float* way, std::uint32_t* keys);
};
} // namespace effects

XR_KERNELS_TO_AVX2(effects::ColumnKernels, effects_columns)
