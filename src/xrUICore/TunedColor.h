// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

#include <array>

namespace ui::tuned
{
// "red, green, blue, opacity", each up to 255.
inline void Color(const Tuning::Section& in, u32& color, pcstr key)
{
    std::array<u32, 4> parts{};
    in(parts, key, 0, 255);
    color = color_rgba(parts[0], parts[1], parts[2], parts[3]);
}
} // namespace ui::tuned
