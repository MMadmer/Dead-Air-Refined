// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"

#include <array>
#include <optional>
#include <string_view>

namespace anomaly
{
// What an anomaly does to the objects inside.
enum class Force : u8
{
    none,
    burst, // strikes all about it at once
    hairs, // the same, woken by movement alone
    mire, // strikes and slows as long as the blowout lasts
    whirl, // draws in and lifts, then throws out and tears
    dose, // the longer inside, the more, and to the player alone
    weightless, // what is inside has no weight
};

// The words of `force` in the section of an anomaly, in the order of the kinds.
inline constexpr std::array<std::string_view, 7> force_names{ "none", "burst", "hairs", "mire", "whirl", "dose", "weightless" };
static_assert(force_names.size() == size_t(Force::weightless) + 1);

// Nothing for a word that is none of them.
constexpr std::optional<Force> force_by_name(const std::string_view name)
{
    for (size_t i = 0; i < force_names.size(); ++i)
        if (force_names[i] == name)
            return Force(i);
    return {};
}
} // namespace anomaly
