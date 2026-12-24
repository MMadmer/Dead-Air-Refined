// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Services.h"

namespace xray::start
{
// All the program is made of. The command line outlives it.
[[nodiscard]] std::span<const Service> engine_services(pcstr command_line);

// The program ends without stopping its services: gives back what Windows would keep changed until the player signs out.
void give_back_system_settings();
} // namespace xray::start
