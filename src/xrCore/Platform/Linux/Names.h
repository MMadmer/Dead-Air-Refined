// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <optional>
#include <string>
#include <string_view>

// The two ways to write the name of a file: the engine's (the text page of the game, `\\` between the parts) and the
// disk's (UTF-8, `/`).
namespace Platform
{
[[nodiscard]] std::string name_on_disk(std::string_view name);
// Nothing for a name the text page cannot say.
[[nodiscard]] std::optional<std::string> name_of_engine(std::string_view name);
} // namespace Platform
