// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Names.h"

#include "xrCore/Text/CodePage.h"

#include <algorithm>

namespace Platform
{
std::string name_on_disk(const std::string_view name)
{
    size_t at = 0;
    while (at < name.size() && NextUtf8(name, at) != NotUtf8)
        ;
    // (Two writings meet: a name that is UTF-8 already came from the system, a variable or an argument.)
    std::string said = at == name.size() ? std::string(name) : std::string(PageToUtf8(name, CodePage::Cyrillic));
    std::ranges::replace(said, '\\', '/');
    return said;
}

std::optional<std::string> name_of_engine(const std::string_view name)
{
    std::string said;
    said.reserve(name.size());
    for (size_t at = 0; at < name.size();)
    {
        const char32_t c = NextUtf8(name, at);
        char byte;
        if (c == NotUtf8 || c == '\\' || !ByteOf(c, CodePage::Cyrillic, byte))
            return std::nullopt;
        said += byte == '/' ? '\\' : byte;
    }
    return said;
}
} // namespace Platform
