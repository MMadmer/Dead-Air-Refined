// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/WideText.h"

#include "xrCore/Text/CodePage.h"

// (A wide character is a whole one here, not a half of UTF-16.)
namespace Platform
{
std::wstring Widen(const std::string_view utf8)
{
    std::wstring wide;
    wide.reserve(utf8.size());
    for (size_t at = 0; at < utf8.size();)
    {
        const char32_t c = NextUtf8(utf8, at);
        at += c == NotUtf8;
        wide += c == NotUtf8 ? L'\xFFFD' : static_cast<wchar_t>(c);
    }
    return wide;
}

std::string Narrow(const std::wstring_view text)
{
    std::string utf8;
    utf8.reserve(text.size());
    for (const wchar_t wide : text)
    {
        const char32_t c = static_cast<char32_t>(wide);
        const u32 more = c < 0x80 ? 0 : c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        constexpr u8 first[] = {0x00, 0xC0, 0xE0, 0xF0};
        utf8 += static_cast<char>(first[more] | c >> 6 * more);
        for (u32 left = more; left--;)
            utf8 += static_cast<char>(0x80 | (c >> 6 * left & 0x3F));
    }
    return utf8;
}

std::wstring WidenAnsi(const std::string_view text) { return Widen(PageToUtf8(text, CodePage::Cyrillic)); }
std::string NarrowAnsi(const std::wstring_view text) { return Utf8ToPage(Narrow(text), CodePage::Cyrillic).c_str(); }
} // namespace Platform
