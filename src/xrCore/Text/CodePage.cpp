// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "CodePage.h"

#include <atomic>

namespace
{
std::atomic<CodePage> s_text_page{CodePage::Cyrillic};

using UpperHalf = std::array<char16_t, 0x80>;

// A byte of a page that stands for nothing is the control character of its value.
constexpr UpperHalf kCentralEuropean = {
    0x20AC, 0x0081, 0x201A, 0x0083, 0x201E, 0x2026, 0x2020, 0x2021, 0x0088, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
    0x00A0, 0x02C7, 0x02D8, 0x0141, 0x00A4, 0x0104, 0x00A6, 0x00A7, 0x00A8, 0x00A9, 0x015E, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x017B,
    0x00B0, 0x00B1, 0x02DB, 0x0142, 0x00B4, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x0105, 0x015F, 0x00BB, 0x013D, 0x02DD, 0x013E, 0x017C,
    0x0154, 0x00C1, 0x00C2, 0x0102, 0x00C4, 0x0139, 0x0106, 0x00C7, 0x010C, 0x00C9, 0x0118, 0x00CB, 0x011A, 0x00CD, 0x00CE, 0x010E,
    0x0110, 0x0143, 0x0147, 0x00D3, 0x00D4, 0x0150, 0x00D6, 0x00D7, 0x0158, 0x016E, 0x00DA, 0x0170, 0x00DC, 0x00DD, 0x0162, 0x00DF,
    0x0155, 0x00E1, 0x00E2, 0x0103, 0x00E4, 0x013A, 0x0107, 0x00E7, 0x010D, 0x00E9, 0x0119, 0x00EB, 0x011B, 0x00ED, 0x00EE, 0x010F,
    0x0111, 0x0144, 0x0148, 0x00F3, 0x00F4, 0x0151, 0x00F6, 0x00F7, 0x0159, 0x016F, 0x00FA, 0x0171, 0x00FC, 0x00FD, 0x0163, 0x02D9};
constexpr UpperHalf kCyrillic = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
    0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F};
constexpr UpperHalf kWestern = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    0x00A0, 0x00A1, 0x00A2, 0x00A3, 0x00A4, 0x00A5, 0x00A6, 0x00A7, 0x00A8, 0x00A9, 0x00AA, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x00AF,
    0x00B0, 0x00B1, 0x00B2, 0x00B3, 0x00B4, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x00B9, 0x00BA, 0x00BB, 0x00BC, 0x00BD, 0x00BE, 0x00BF,
    0x00C0, 0x00C1, 0x00C2, 0x00C3, 0x00C4, 0x00C5, 0x00C6, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CC, 0x00CD, 0x00CE, 0x00CF,
    0x00D0, 0x00D1, 0x00D2, 0x00D3, 0x00D4, 0x00D5, 0x00D6, 0x00D7, 0x00D8, 0x00D9, 0x00DA, 0x00DB, 0x00DC, 0x00DD, 0x00DE, 0x00DF,
    0x00E0, 0x00E1, 0x00E2, 0x00E3, 0x00E4, 0x00E5, 0x00E6, 0x00E7, 0x00E8, 0x00E9, 0x00EA, 0x00EB, 0x00EC, 0x00ED, 0x00EE, 0x00EF,
    0x00F0, 0x00F1, 0x00F2, 0x00F3, 0x00F4, 0x00F5, 0x00F6, 0x00F7, 0x00F8, 0x00F9, 0x00FA, 0x00FB, 0x00FC, 0x00FD, 0x00FE, 0x00FF};

// What the letters from U+00C0 on are without their marks.
constexpr std::string_view kPlainLetters =
    "AAAAAA?CEEEEIIII?NOOOOO?OUUUUY??aaaaaa?ceeeeiiii?nooooo?ouuuuy?y"
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiI???JjKk?LlLlLl?"
    "?LlNnNnNn???OoOoOo??RrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZz?";

constexpr const UpperHalf& upper(CodePage page)
{
    switch (page)
    {
    case CodePage::CentralEuropean: return kCentralEuropean;
    case CodePage::Western: return kWestern;
    default: return kCyrillic;
    }
}

// The nearest sign of ASCII for a character a page lacks; 0: there is none.
constexpr char nearest(char32_t c)
{
    if (c >= 0xC0 && c < 0xC0 + kPlainLetters.size())
        return kPlainLetters[c - 0xC0] == '?' ? 0 : kPlainLetters[c - 0xC0];
    if ((c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x3000)
        return ' ';
    switch (c)
    {
    case 0x2010:
    case 0x2011:
    case 0x2012:
    case 0x2013:
    case 0x2014:
    case 0x2015:
    case 0x2212: return '-';
    case 0x2018:
    case 0x2019:
    case 0x2032: return '\'';
    case 0x201C:
    case 0x201D:
    case 0x2033: return '"';
    case 0x2044:
    case 0x2215: return '/';
    case 0x2190: return '<';
    case 0x2192: return '>';
    case 0x2191: return '^';
    case 0x2264:
    case 0x2265: return '=';
    default: return 0;
    }
}

// Where the cases of a letter stand side by side. 1: the upper one is even, 2: it is odd, 0: they stand elsewhere.
constexpr int pair_of(const char16_t c)
{
    if ((c >= 0x100 && c <= 0x137 && c != 0x130 && c != 0x131) || (c >= 0x14A && c <= 0x177) || (c >= 0x200 && c <= 0x21F) ||
        (c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F) ||
        (c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF))
        return 1;
    return (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E) || (c >= 0x4C1 && c <= 0x4CE) ? 2 : 0;
}

// The Greek letters with a mark: the upper case and the lower one.
constexpr std::pair<char16_t, char16_t> kGreekMarked[] = {{0x386, 0x3AC}, {0x388, 0x3AD}, {0x389, 0x3AE}, {0x38A, 0x3AF},
    {0x38C, 0x3CC}, {0x38E, 0x3CD}, {0x38F, 0x3CE}};

void append_utf8(xr_string& to, char32_t c)
{
    if (c < 0x80)
        to += char(c);
    else if (c < 0x800)
    {
        to += char(0xC0 | c >> 6);
        to += char(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        to += char(0xE0 | c >> 12);
        to += char(0x80 | (c >> 6 & 0x3F));
        to += char(0x80 | (c & 0x3F));
    }
    else
    {
        to += char(0xF0 | c >> 18);
        to += char(0x80 | (c >> 12 & 0x3F));
        to += char(0x80 | (c >> 6 & 0x3F));
        to += char(0x80 | (c & 0x3F));
    }
}

void append_in_page(xr_string& to, char32_t c, CodePage page)
{
    if (page == CodePage::Utf8)
        return append_utf8(to, c);
    char byte;
    if (!ByteOf(c, page, byte))
        byte = nearest(c) ? nearest(c) : '?';
    to += byte;
}
} // namespace

CodePage TextPage() { return s_text_page.load(std::memory_order_relaxed); }
void SetTextPage(const CodePage page) { s_text_page.store(page, std::memory_order_relaxed); }

char16_t CharacterOf(u8 byte, CodePage page) { return byte < 0x80 ? char16_t(byte) : upper(page)[byte - 0x80]; }

bool ByteOf(char32_t character, CodePage page, char& byte)
{
    if (character < 0x80)
    {
        byte = char(character);
        return true;
    }
    if (page == CodePage::Utf8)
        return false;
    const UpperHalf& half = upper(page);
    const auto it = std::find(half.begin(), half.end(), character);
    if (it == half.end())
        return false;
    byte = char(0x80 + (it - half.begin()));
    return true;
}

char16_t LowerOf(const char16_t c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3AB && c != 0x3A2) ||
        (c >= 0x410 && c <= 0x42F))
        return c + 0x20;
    if (c >= 0x400 && c <= 0x40F)
        return c + 0x50;
    if (c >= 0x531 && c <= 0x556)
        return c + 0x30;
    if (c == 0x178)
        return 0xFF;
    if (const auto it = std::ranges::find(kGreekMarked, c, &std::pair<char16_t, char16_t>::first); it != std::end(kGreekMarked))
        return it->second;
    const int pair = pair_of(c);
    return pair && c % 2 == pair - 1 ? c + 1 : c;
}

char16_t UpperOf(const char16_t c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3CB && c != 0x3C2) ||
        (c >= 0x430 && c <= 0x44F))
        return c - 0x20;
    if (c >= 0x450 && c <= 0x45F)
        return c - 0x50;
    if (c >= 0x561 && c <= 0x586)
        return c - 0x30;
    if (c == 0xFF)
        return 0x178;
    if (const auto it = std::ranges::find(kGreekMarked, c, &std::pair<char16_t, char16_t>::second); it != std::end(kGreekMarked))
        return it->first;
    const int pair = pair_of(c);
    return pair && c % 2 != pair - 1 ? c - 1 : c;
}

char LowerOf(const char byte, const CodePage page)
{
    char other;
    return ByteOf(LowerOf(CharacterOf(u8(byte), page)), page, other) ? other : byte;
}

char UpperOf(const char byte, const CodePage page)
{
    char other;
    return ByteOf(UpperOf(CharacterOf(u8(byte), page)), page, other) ? other : byte;
}

char32_t NextUtf8(std::string_view text, size_t& at)
{
    const auto byte = [&](size_t i) { return i < text.size() ? u8(text[i]) : u8(0); };
    const u8 first = byte(at);
    if (first < 0x80)
    {
        ++at;
        return first;
    }
    const u32 more = first >= 0xC2 && first < 0xE0 ? 1 : (first & 0xF0) == 0xE0 ? 2 : first >= 0xF0 && first < 0xF5 ? 3 : 0;
    char32_t c = more ? first & 0x3F >> more : 0;
    for (u32 i = 1; i <= more; ++i)
    {
        if ((byte(at + i) & 0xC0) != 0x80)
            return NotUtf8;
        c = c << 6 | (byte(at + i) & 0x3F);
    }
    // A form longer than the character needs, and halves of the pairs of UTF-16, are no UTF-8.
    if (!more || (more == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (more == 3 && (c < 0x10000 || c > 0x10FFFF)))
        return NotUtf8;
    at += 1 + more;
    return c;
}

bool IsUtf8(const std::string_view text)
{
    for (size_t at = 0; at < text.size();)
        if (NextUtf8(text, at) == NotUtf8)
            return false;
    return true;
}

xr_string PageToUtf8(std::string_view text, CodePage page)
{
    xr_string out;
    out.reserve(text.size() * 2);
    for (size_t at = 0; at < text.size();)
        append_utf8(out, NextCharacter(text, at, page));
    return out;
}

xr_string Utf8ToPage(std::string_view text, CodePage page)
{
    if (page == CodePage::Utf8)
        return IsUtf8(text) ? xr_string(text) : PageToUtf8(text, CodePage::Cyrillic);
    xr_string out;
    out.reserve(text.size());
    for (size_t at = 0; at < text.size();)
    {
        const char32_t c = NextUtf8(text, at);
        if (c == NotUtf8)
            return xr_string(text);
        append_in_page(out, c, page);
    }
    return out;
}

char32_t NextCharacter(const std::string_view text, size_t& at, const CodePage page)
{
    if (page == CodePage::Utf8)
        if (const char32_t c = NextUtf8(text, at); c != NotUtf8)
            return c;
    return CharacterOf(u8(text[at++]), page);
}

size_t CharacterAfter(const std::string_view text, size_t at, const CodePage page)
{
    if (at >= text.size())
        return text.size();
    NextCharacter(text, at, page);
    return at;
}

size_t CharacterCount(const std::string_view text, const CodePage page)
{
    size_t count = 0;
    for (size_t at = 0; at < text.size(); at = CharacterAfter(text, at, page))
        ++count;
    return count;
}

size_t WholeCharacters(const std::string_view text, const size_t size, const CodePage page)
{
    if (size >= text.size())
        return text.size();
    constexpr size_t longest = 4;
    for (size_t back = 1; page == CodePage::Utf8 && back < std::min(longest, size + 1); ++back)
    {
        // One that begins before the cut and ends after it is left out.
        size_t end = size - back;
        if (NextUtf8(text, end) != NotUtf8 && end > size)
            return size - back;
    }
    return size;
}

size_t CharacterBefore(const std::string_view text, const size_t at, const CodePage page)
{
    if (!at)
        return 0;
    if (page == CodePage::Utf8)
    {
        constexpr size_t longest = 4;
        for (size_t size = 2; size <= std::min(at, longest); ++size)
        {
            size_t end = at - size;
            if (NextUtf8(text, end) != NotUtf8 && end == at)
                return at - size;
        }
    }
    return at - 1;
}

xr_string InPage(const char32_t character, const CodePage page)
{
    xr_string out;
    append_in_page(out, character, page);
    return out;
}

xr_string Capitalised(const std::string_view text, CodePage page)
{
    if (text.empty())
        return {};
    // A mod may give words in UTF-8 to a game in another page.
    if (u8(text.front()) >= 0x80 && IsUtf8(text))
        page = CodePage::Utf8;
    size_t rest = 0;
    const char32_t first = NextCharacter(text, rest, page);
    const char32_t raised = first < 0x10000 ? char32_t(UpperOf(char16_t(first))) : first;
    char byte;
    // A letter whose capital the page lacks stays as it is.
    if (raised == first || (page != CodePage::Utf8 && !ByteOf(raised, page, byte)))
        return xr_string(text);
    return InPage(raised, page).append(text.substr(rest));
}
