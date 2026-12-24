// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <cstdint>

namespace gvk
{
enum class Stage : std::uint8_t
{
    VS = 0,
    PS,
    GS,
    HS,
    DS,
    CS,
    Count
};

// A shader's constant buffer: a range of the frame's memory (Context::WriteConstants). It holds until that frame ends
// (Context::Frame). An empty one reads as zeros.
struct Constants
{
    std::uint64_t buffer = 0;
    std::uint32_t offset = 0;
    std::uint32_t bytes = 0;

    bool operator==(const Constants&) const = default;
};

struct ConstantBinding
{
    Constants constants;
    std::uint32_t slot = 0;
    Stage stage = Stage::VS;
};
} // namespace gvk
