// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The code pages the game's texts are written in, one byte a character, and UTF-8. The tables are the engine's own: a
// text reads the same whatever the language of the system is.
#pragma once

#include "xrCore/xr_types.h"
#include "xrCommon/xr_string.h"

#include <string_view>

enum class CodePage : u16
{
    CentralEuropean = 1250,
    Cyrillic = 1251,
    Western = 1252,
};

char16_t CharacterOf(u8 byte, CodePage page);
// False: the page lacks the character.
bool ByteOf(char32_t character, CodePage page, char& byte);

// The other case of a letter the pages hold; a character without one stays. A letter whose other case the page lacks
// keeps its byte.
char16_t LowerOf(char16_t character);
char16_t UpperOf(char16_t character);
char LowerOf(char byte, CodePage page);
char UpperOf(char byte, CodePage page);

constexpr char32_t NotUtf8 = 0xFFFFFFFF;
// The character at `at`, which moves past it; NotUtf8, and `at` stays, where the bytes are none.
char32_t NextUtf8(std::string_view text, size_t& at);

xr_string PageToUtf8(std::string_view text, CodePage page = CodePage::Cyrillic);
// A character the page lacks becomes the nearest sign of ASCII, or a question mark. A text that is not UTF-8 was written
// in the page already and stays as it is.
xr_string Utf8ToPage(std::string_view text, CodePage page = CodePage::Cyrillic);
