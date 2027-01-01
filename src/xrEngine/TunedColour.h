// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/_color.h"

// "red, green, blue, opacity" of a table, each 0..255, as the colour the engine and ImGui draw with.
inline void TunedColour(const Tuning::Section& in, u32& colour, pcstr key)
{
    std::array<u32, 4> parts{};
    in(parts, key, 0, 255);
    colour = color_rgba(parts[0], parts[1], parts[2], parts[3]);
}
