// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"
#include "xrCore/_vector2.h"
#include "xrCore/xr_ini.h"

#include <algorithm>
#include <cmath>
#include <optional>

// How the tables of the sound engine are read. What a line does not say stays as it is.
namespace SoundTable
{
template <typename Function>
void each_listed(const CInifile& ini, pcstr section, pcstr key, Function&& function)
{
    if (!ini.line_exist(section, key))
        return;
    pcstr list = ini.r_string(section, key);
    for (int i = 0, count = list ? _GetItemCount(list) : 0; i < count; ++i)
    {
        string_path item;
        _GetItem(list, i, item);
        if (*item)
            function(xr_string(item));
    }
}

// Every line of a section that is a list of its own: what stands before the sign and what after it.
template <typename Function>
void each_line(const CInifile& ini, pcstr section, Function&& function)
{
    if (!ini.section_exist(section))
        return;
    for (const CInifile::Item& line : ini.r_section(section).Data)
        if (line.first.size())
            function(line.first.c_str(), line.second.size() ? line.second.c_str() : "");
}

// Empty without one.
[[nodiscard]] inline xr_string read_word(const CInifile& ini, pcstr section, pcstr key)
{
    pcstr word = ini.line_exist(section, key) ? ini.r_string(section, key) : nullptr;
    return word ? word : "";
}

// Nothing without a line, or when it says no number.
[[nodiscard]] inline std::optional<float> read_number(const CInifile& ini, pcstr section, pcstr key)
{
    const xr_string word = read_word(ini, section, key);
    const float number = float(atof(word.c_str()));
    return word.empty() || !std::isfinite(number) ? std::nullopt : std::optional(number);
}

inline void read_bounded(const CInifile& ini, pcstr section, pcstr key, float& value, float least, float most)
{
    if (const auto number = read_number(ini, section, key))
        value = std::clamp(*number, least, most);
}

// "1.5, 3"; what is not there is as `otherwise` has it.
[[nodiscard]] inline Fvector2 two_numbers(pcstr text, Fvector2 otherwise)
{
    string64 number;
    for (int i = 0, count = std::min(_GetItemCount(text), 2); i < count; ++i)
        if (const float told = *_GetItem(text, i, number) ? float(atof(number)) : NAN; std::isfinite(told))
            (i ? otherwise.y : otherwise.x) = told;
    return otherwise;
}

inline void read_two(const CInifile& ini, pcstr section, pcstr key, float& first, float& second)
{
    const xr_string word = read_word(ini, section, key);
    if (word.empty())
        return;
    const Fvector2 numbers = two_numbers(word.c_str(), { first, second });
    first = numbers.x;
    second = numbers.y;
}
} // namespace SoundTable
