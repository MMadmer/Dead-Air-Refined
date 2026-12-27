// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers curves are read from, of all effects side by side. A table that is there already is not put a second time.
#pragma once

#include "xrCore/xrCore.h"

#include <optional>
#include <span>
#include <string_view>

namespace effects::tables
{
constexpr u32 room = 16u << 20; // numbers
constexpr std::string_view no_room = "the pictures, fields and curves of all effects together take more than their room";

// Where the table begins, for good; nothing when there is no room for it.
std::optional<u32> put(std::span<const float> table);
const float* begin();
u32 size();
} // namespace effects::tables
