// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrEngine/KeptBindings.h"

#include <algorithm>
#include <string_view>

namespace
{
constexpr size_t most_lines = 1024, longest_word = 63;

// "<module>.<name>", or one of the quick slots a module adds.
bool is_added_name(const std::string_view name)
{
    const auto is_sign = [](const char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    };
    return !name.empty() && name.size() <= longest_word && std::ranges::all_of(name, is_sign) &&
        (name.find('.') != name.npos || name.starts_with("quick_use_"));
}
} // namespace

bool KeptBindings::Keep(const pcstr command, const pcstr action, const pcstr key)
{
    if (!is_added_name(action) || (key && xr_strlen(key) > longest_word))
        return false;
    const auto it = std::ranges::find_if(
        m_lines, [&](const Line& line) { return line.command == command && line.action == action; });
    if (it != m_lines.end())
        it->key = key ? key : "";
    else if (m_lines.size() < most_lines)
        m_lines.push_back({command, action, key ? key : ""});
    return true;
}

void KeptBindings::Forget(const pcstr key)
{
    std::erase_if(m_lines, [key](const Line& line) { return !line.key.empty() && !xr_stricmp(line.key.c_str(), key); });
}

void KeptBindings::Save(const pcstr command, IWriter& file) const
{
    for (const Line& line : m_lines)
    {
        if (line.command == command)
            file.w_printf("%s %s%s%s\r\n", command, line.action.c_str(), line.key.empty() ? "" : " ", line.key.c_str());
    }
}
