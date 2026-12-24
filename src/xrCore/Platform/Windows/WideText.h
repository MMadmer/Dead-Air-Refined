// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Text at the edge of Windows, whose calls take UTF-16. The code pages of the game's own texts are xrCore/Text/CodePage.h.
#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace Platform
{
inline std::wstring Widen(const std::string_view text, const UINT page = CP_UTF8)
{
    const int size = static_cast<int>(text.size());
    // No page makes more units of UTF-16 of a text than it has bytes.
    std::wstring wide(text.size(), L'\0');
    wide.resize(MultiByteToWideChar(page, 0, text.data(), size, wide.data(), size));
    return wide;
}

inline std::string Narrow(const std::wstring_view text, const UINT page = CP_UTF8)
{
    const int size = static_cast<int>(text.size());
    // A unit is three bytes of UTF-8 at the most, four of GB18030.
    std::string narrow(text.size() * 4, '\0');
    narrow.resize(WideCharToMultiByte(
        page, 0, text.data(), size, narrow.data(), static_cast<int>(narrow.size()), nullptr, nullptr));
    return narrow;
}
} // namespace Platform
