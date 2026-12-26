// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Functions.h"

#include <algorithm>

namespace effects
{
namespace
{
constexpr WorldFunction functions[]{{}};
} // namespace

const WorldFunction& world_function(const u32 number) { return functions[number]; }

u32 find_world_function(const std::string_view name)
{
    const auto found = std::ranges::find(functions, name, &WorldFunction::name);
    return found == std::end(functions) ? no_node : u32(found - std::begin(functions));
}
} // namespace effects
