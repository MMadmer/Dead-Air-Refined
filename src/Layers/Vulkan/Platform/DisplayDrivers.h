// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <string>
#include <vector>

namespace Platform
{
// What the system knows of a display adapter's driver.
struct DisplayDriver
{
    u32 vendor{}, device{}, subsystem{}, revision{};
    std::string name; // in the game's code page
    u64 version{}; // four parts in 16 bits each, the first in the highest; zero when it is not known
    u64 memory{}; // of the adapter's own; zero when it is not known
};
// One for every adapter; none where the system keeps no such list.
[[nodiscard]] std::vector<DisplayDriver> display_drivers();
} // namespace Platform
