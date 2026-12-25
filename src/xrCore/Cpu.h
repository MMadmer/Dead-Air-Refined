// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xr_types.h"

#include <string>

// The processor the game runs on. The program is compiled for any x64 one: what needs more is chosen by
// the features below, for loops over arrays by Simd/Kernels.h.
namespace CPU
{
struct Features
{
    bool sse42{};
    bool clmul{}; // a multiplication without carries, PCLMULQDQ
    bool sha{};
    bool avx{};
    // AVX2 with what every processor that has it brings along: FMA3, F16C, BMI1 and BMI2.
    bool avx2{};
    // AVX-512 as Ice Lake and Zen 4 have it: F, CD, BW, DQ, VL, VBMI, VBMI2, VNNI, BITALG, VPOPCNTDQ, GFNI and VPCLMULQDQ.
    // The first processors with a part of it slow down for its registers, and are not counted.
    bool avx512{};
};
const Features& Has() noexcept;

// The steady clock and its ticks in a second.
constexpr u64 qpc_freq = 1'000'000'000;
u64 QPC() noexcept;
inline u64 Microseconds() noexcept { return QPC() / (qpc_freq / 1'000'000); }

// Milliseconds since the start of the program.
u32 GetTicks() noexcept;

// Of its maker, empty when it does not say.
std::string Name();
void LogFeatures();

// Denormal floats are zero in every thread of the engine; a thread it did not start itself says so with this.
void InitializeThread();
} // namespace CPU
