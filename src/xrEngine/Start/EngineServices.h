// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Services.h"

namespace xray::start
{
// All the program is made of. The command line outlives it.
[[nodiscard]] std::span<const Service> engine_services(pcstr command_line);
} // namespace xray::start
