// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/DisplayDrivers.h"

namespace Platform
{
// Vulkan names the adapter and its memory; the system has nothing to add.
std::vector<DisplayDriver> display_drivers() { return {}; }
} // namespace Platform
