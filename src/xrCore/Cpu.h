// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xr_types.h"

#include <string>

// The processor the game runs on. The program is compiled for any x64 one: what needs more is chosen by the flags below.
namespace CPU
{
extern const bool HasSSE42;
extern const bool HasClmul; // a multiplication without carries, PCLMULQDQ
extern const bool HasAVX;
// AVX2 with what every processor that has it brings along: FMA3, F16C, BMI1 and BMI2.
extern const bool HasAVX2;
extern const bool HasAVX512F;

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
