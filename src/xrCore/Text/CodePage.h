// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The code pages the game's texts are written in, one byte a character, and UTF-8. The tables are the engine's own: a
// text reads the same whatever the language of the system is.
//
// The texts of the game are in the page of its language: one of the three of a byte, or UTF-8 itself. A byte of a text in
// UTF-8 that is none of a character of it comes from an old config or an old mod and is read as Windows-1251.
#pragma once

#include "xrCore/xr_types.h"
#include "xrCommon/xr_string.h"

#include <string_view>

enum class CodePage : u16
{
    CentralEuropean = 1250,
    Cyrillic = 1251,
    Western = 1252,
    Utf8 = 65001,
};

// The page of the game's texts now, which the language in use sets.
CodePage TextPage();
void SetTextPage(CodePage page);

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

bool IsUtf8(std::string_view text);

xr_string PageToUtf8(std::string_view text, CodePage page = TextPage());
// A character the page lacks becomes the nearest sign of ASCII, or a question mark. A text that is not UTF-8 was written
// in the page already and stays as it is.
xr_string Utf8ToPage(std::string_view text, CodePage page = TextPage());

// A text of the page, character by character: one is a byte, or several in UTF-8.
char32_t NextCharacter(std::string_view text, size_t& at, CodePage page = TextPage());
// Where the character at `at` ends, and where the one before it begins; the ends of the text themselves stay.
size_t CharacterAfter(std::string_view text, size_t at, CodePage page = TextPage());
size_t CharacterBefore(std::string_view text, size_t at, CodePage page = TextPage());
size_t CharacterCount(std::string_view text, CodePage page = TextPage());
// How many bytes of the first `size` are whole characters.
size_t WholeCharacters(std::string_view text, size_t size, CodePage page = TextPage());
// A character as the page writes it, the nearest sign when it lacks it.
xr_string InPage(char32_t character, CodePage page = TextPage());
// The text with its first letter a capital.
xr_string Capitalised(std::string_view text, CodePage page = TextPage());
