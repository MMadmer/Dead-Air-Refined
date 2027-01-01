// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Numbers the modules give to the shaders they bring: the constant xms_user_<name> of a shader reads the number <name>. A number
// nobody has given is zero. No constant of the engine has this prefix, so none of them is reached from here.
#pragma once

#include "xrCore/_vector4.h"

#include <optional>
#include <string_view>

namespace ShaderNumbers
{
inline constexpr std::string_view prefix = "xms_user_";
inline constexpr u32 most = 256;
inline constexpr size_t longest_name = 48;

// Small letters of Latin, digits and underscores.
constexpr bool IsName(const std::string_view name)
{
    if (name.empty() || name.size() > longest_name)
        return false;
    for (const char c : name)
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '_')
            return false;
    return true;
}

// The place of a number, one and the same as long as the program runs. Nothing: the name is none, or there are as many as there
// may be. Any thread may ask, for shaders load on many.
std::optional<u32> Slot(std::string_view name);

// The game's thread sets; the renderer reads from its tasks.
void Set(u32 slot, const Fvector4& value);
Fvector4 Get(u32 slot);
void Forget(); // every number is zero again
} // namespace ShaderNumbers
