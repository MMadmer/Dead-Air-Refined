// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/WideText.h"

#include <windows.h>

namespace Platform
{
namespace
{
std::wstring widen(const UINT page, const std::string_view text)
{
    // No page makes more units of UTF-16 of a text than it has bytes.
    const int size = static_cast<int>(text.size());
    std::wstring wide(text.size(), L'\0');
    wide.resize(MultiByteToWideChar(page, 0, text.data(), size, wide.data(), size));
    return wide;
}

std::string narrow(const UINT page, const std::wstring_view text)
{
    // A unit is three bytes of UTF-8 at the most, four of GB18030.
    std::string bytes(text.size() * 4, '\0');
    bytes.resize(WideCharToMultiByte(page, 0, text.data(), static_cast<int>(text.size()), bytes.data(),
        static_cast<int>(bytes.size()), nullptr, nullptr));
    return bytes;
}
} // namespace

std::wstring Widen(const std::string_view utf8) { return widen(CP_UTF8, utf8); }
std::string Narrow(const std::wstring_view text) { return narrow(CP_UTF8, text); }
std::wstring WidenAnsi(const std::string_view text) { return widen(CP_ACP, text); }
std::string NarrowAnsi(const std::wstring_view text) { return narrow(CP_ACP, text); }
} // namespace Platform
