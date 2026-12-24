// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

// The whole run of the program, by the line it was started with. Each system calls it from its own way in (Platform\).
int run_program(pcstr command_line);
