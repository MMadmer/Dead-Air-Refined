// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers curves are read from, of all effects side by side. A table that is there already is not put a second time.
#pragma once

#include "xrCore/xrCore.h"

#include <span>

namespace effects::tables
{
constexpr u32 room = 4u << 20; // numbers

// Where the table begins, for good.
u32 put(std::span<const float> table);
const float* begin();
u32 size();
} // namespace effects::tables
