// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <string_view>

// `folder` ends with its delimiter, `extension` begins with its dot; either may be empty.
struct PathParts
{
    std::string_view folder;
    std::string_view name;
    std::string_view extension;

    explicit constexpr PathParts(const std::string_view path)
    {
        const size_t name_at = path.find_last_of("\\/:") + 1;
        const size_t dot = std::min(path.rfind('.'), path.size());
        const size_t end = dot < name_at ? path.size() : dot;
        folder = path.substr(0, name_at);
        name = path.substr(name_at, end - name_at);
        extension = path.substr(end);
    }
};
