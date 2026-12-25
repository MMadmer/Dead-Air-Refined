// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Kernels.h"

#include "xrCore/Cpu.h"
#include "xrCore/Platform/System.h"

#include <algorithm>
#include <string>

namespace simd
{
namespace
{
constexpr const char* NAMES[std::size(LEVELS)]{ "base", "avx2", "avx512" };

Level choose()
{
    const Level highest = CPU::Has().avx512 ? Level::Avx512 : CPU::Has().avx2 ? Level::Avx2 : Level::Base;
    const std::string asked = Platform::variable("GRIZZLY_SIMD");
    for (const Level level : LEVELS)
        if (asked == NAMES[size_t(level)])
            return std::min(level, highest);
    return highest;
}
} // namespace

Level level() noexcept
{
    static const Level chosen = choose();
    return chosen;
}

const char* name(const Level level) noexcept { return NAMES[size_t(level)]; }
} // namespace simd
