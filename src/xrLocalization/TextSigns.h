// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The signs of a text of the interface: characters, and the marks that stand for the key of an action.
#pragma once

#include "xrCore/Text/CodePage.h"

#include <array>
#include <string_view>

// Two bytes with the action's id follow the mark. Both lie above ASCII, so whatever looks for a space, a tag, a line break or
// a format in the text finds none in them.
constexpr char GAME_ACTION_MARK = 27; // escape symbol

constexpr std::array<char, 4> ActionMark(u32 action)
{
    return {GAME_ACTION_MARK, char(0x80 | (action >> 6 & 0x3f)), char(0x80 | (action & 0x3f)), '\0'};
}

struct TextSign
{
    u32 begin, end; // its bytes in the text
    u16 code;       // the character, or the id of the action
    bool action;
};

// Reads a text sign by sign: bytes of a code page or, for a font that has more characters than a byte, UTF-8 of up to
// three bytes a character. A text that is not UTF-8 throughout is read as bytes by such a font too.
//
// `page`: of the texts of the game. When that is UTF-8 itself, one text may be put together of parts of the game and of an old
// mod: a byte that is none of a character is one of Windows-1251, and a character beyond the first plane is a sign that is
// not there.
class TextSigns
{
public:
    TextSigns(std::string_view text, bool utf8, CodePage page = CodePage::Cyrillic)
        : m_text(text), m_mixed(utf8 && page == CodePage::Utf8), m_utf8(utf8)
    {
        TextSign sign;
        while (m_utf8 && !m_mixed && Next(sign)) {}
        m_at = 0;
    }

    // Whether the text is read as UTF-8; otherwise a character is a byte.
    bool Utf8() const { return m_utf8; }

    bool Next(TextSign& sign)
    {
        if (m_at >= m_text.size())
            return false;

        const u8 first = Byte(m_at);
        u32 size = 1;
        u16 code = first;
        bool action = false;
        if (first == GAME_ACTION_MARK && Continues(m_at + 1) && Continues(m_at + 2))
        {
            size = 3;
            code = Tail(2);
            action = true;
        }
        else if (m_utf8 && first >= 0x80)
        {
            if ((first & 0xe0) == 0xc0 && Continues(m_at + 1))
            {
                size = 2;
                code = u16((first & 0x1f) << 6 | Tail(1));
            }
            else if ((first & 0xf0) == 0xe0 && Continues(m_at + 1) && Continues(m_at + 2))
            {
                size = 3;
                code = u16((first & 0x0f) << 12 | Tail(2));
            }
            else if (!m_mixed)
                m_utf8 = false;
            else if ((first & 0xf8) == 0xf0 && Continues(m_at + 1) && Continues(m_at + 2) && Continues(m_at + 3))
            {
                size = 4;
                code = NoCharacter;
            }
            else
                code = CharacterOf(first, CodePage::Cyrillic);
        }

        sign = {m_at, m_at + size, code, action};
        m_at += size;
        return true;
    }

private:
    u8 Byte(u32 at) const { return at < m_text.size() ? u8(m_text[at]) : 0; }
    bool Continues(u32 at) const { return (Byte(at) & 0xc0) == 0x80; }
    // The bits of the bytes that follow the current one.
    u16 Tail(u32 count) const
    {
        u16 bits = 0;
        for (u32 i = 1; i <= count; ++i)
            bits = u16(bits << 6 | (Byte(m_at + i) & 0x3f));
        return bits;
    }

    static constexpr u16 NoCharacter = 0xFFFD;

    std::string_view m_text;
    u32 m_at{};
    const bool m_mixed;
    bool m_utf8;
};

// Full-width punctuation: a font of more than 256 characters sets it off by half its height.
constexpr bool IsNeedSpaceCharacter(u16 c)
{
    return c == 0x0020 || c == 0x3000 || c == 0xFF01 || c == 0xFF0C || c == 0xFF0E || c == 0xFF1A || c == 0xFF1B ||
        c == 0xFF1F || c == 0x2026 || c == 0x3002 || c == 0x3001;
}

// A line does not begin with these,
constexpr bool IsBadStartCharacter(u16 c)
{
    return IsNeedSpaceCharacter(c) || c == 0x0021 || c == 0x002C || c == 0x002E || c == 0x003A || c == 0x003B ||
        c == 0x003F || c == 0x0029 || c == 0xFF09;
}

// and does not end with these.
constexpr bool IsBadEndCharacter(u16 c) { return c == 0x0028 || c == 0xFF08 || c == 0x4E00; }
