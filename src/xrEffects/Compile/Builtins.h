// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The functions of the language that are operations of the graph; all others are written in the language itself.
#pragma once

#include "Script.h"

namespace effects
{
struct Builtin
{
    std::string_view name;
    u32 least, most; // values it takes
    Value (*make)(Script& script, const std::vector<Value>& arguments, Place place);
};
const Builtin* find_builtin(std::string_view name);
} // namespace effects
