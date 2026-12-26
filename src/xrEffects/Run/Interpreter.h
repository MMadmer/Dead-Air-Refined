// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Runs a program's steps one after another, each for all particles of a page, where there is no machine code of it: on a
// processor without AVX2. (Included by its kernels: it defines no function.)
#pragma once

#include "xrCore/Simd/Kernels.h"

#include <cstddef>
#include <cstdint>

namespace effects
{
// A step over columns: numbers of columns of the registers, each `stride` numbers long.
struct Work
{
    unsigned char op; // Program/Op.h
    unsigned char by;
    std::uint16_t to, a, b, c;
};

struct InterpreterKernels
{
    void (*run)(const Work* works, std::size_t works_count, float* const* columns, std::size_t lanes, const float* tables);
    // Puts one number into a whole column.
    void (*fill)(float* column, std::uint32_t bits, std::size_t lanes);
    // The lanes whose number is not zero, a bit each.
    std::uint64_t (*truths)(const float* column, std::size_t lanes);
};
} // namespace effects

XR_KERNELS_TO_AVX2(effects::InterpreterKernels, effects_interpreter)
