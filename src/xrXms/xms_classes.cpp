// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xms_classes.h"
#include "xms_actions.h"

#include <algorithm>
#include <string_view>

namespace XMS
{
namespace
{
bool is_class_name(const std::string_view word)
{
    const auto letter = [](const char c) { return (c >= 'a' && c <= 'z') || c == '_'; };
    return !word.empty() && word.size() <= LongestClassName && letter(word.front()) &&
        std::ranges::all_of(word, [&](const char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

// Up to eight characters, as CLASS_ID holds them.
bool is_class_id(const std::string_view word)
{
    return !word.empty() && word.size() <= 8 && std::ranges::all_of(word, [](const char c) { return c > ' ' && c < 127; });
}

std::string_view trimmed(std::string_view text)
{
    const auto blank = [](const char c) { return c == ' ' || c == '\t'; };
    while (!text.empty() && blank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && blank(text.back()))
        text.remove_suffix(1);
    return text;
}
} // namespace

void ReadClassLine(xr_vector<ModuleClass>& classes, const pcstr key, const pcstr value, const pcstr module)
{
    const std::string_view text(value), name(key);
    const size_t comma = text.find(',');
    const std::string_view below = trimmed(text.substr(0, comma));
    const std::string_view script = comma == text.npos ? std::string_view() : trimmed(text.substr(comma + 1));

    pcstr why = nullptr;
    if (!is_class_name(name))
        why = "a name is a-z, 0-9 and _ only, and begins with no digit";
    else if (!is_class_id(below) || !NamesFunction(script))
        why = "<class of the engine>, <script>.<class> is meant";
    else if (std::ranges::any_of(classes, [&](const ModuleClass& row) { return std::string_view(row.name.c_str()) == name; }))
        why = "the name stands there twice, and the first line stays";
    else if (classes.size() == MostClasses)
        why = "a module has up to 64 classes";
    if (why)
    {
        Msg("! XMS: module [%s] [classes] %s left out - %s", module, key, why);
        return;
    }
    classes.push_back({xr_string(name.data(), name.size()), xr_string(below.data(), below.size()),
        xr_string(script.data(), script.size())});
}
} // namespace XMS
