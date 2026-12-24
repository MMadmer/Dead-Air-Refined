// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"

#include <optional>
#include <string_view>

// How the game's tables and the descriptions of modules name sounds and their types.
namespace SoundNames
{
// The game's name of a sound: lower case, back slashes, nothing around it, no .ogg.
[[nodiscard]] xr_string normal(pcstr name);

// `mask` is a name, or one where * stands for any run of characters; both are the game's.
[[nodiscard]] bool matches(pcstr mask, pcstr name);

// The number a file of a series has: `rest` is its name behind the name of the series, "7.ogg". None for one that has no
// number, or not as the game writes it.
[[nodiscard]] std::optional<u32> number_of(std::string_view rest);

// One of ESoundTypes (SoundTypes.h) by its name without SOUND_TYPE_, in lower case. False for no type.
[[nodiscard]] bool type_of(const xr_string& word, u32& type);
} // namespace SoundNames
