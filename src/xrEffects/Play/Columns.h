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
struct ColumnKernels
{
    // Widens a box (the least x, y, z, then the greatest) by the points of the lanes.
    void (*widen)(const float* x, const float* y, const float* z, std::size_t lanes, float* box);
    // The greatest of the numbers, whatever their signs, and of what is given.
    float (*greatest)(const float* column, std::size_t lanes, float than);
    // first, first + every, ... ; up to seven numbers more are written.
    void (*ramp)(float* to, float first, float every, std::size_t lanes);
};
} // namespace effects

XR_KERNELS_TO_AVX2(effects::ColumnKernels, effects_columns)
