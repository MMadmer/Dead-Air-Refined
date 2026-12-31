// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The code pages of the game's texts (xrCore/Text/CodePage.h).
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrCore/Text/CodePage.h"

#include <array>

TEST(codepage, every_byte_comes_back)
{
    xr_string all;
    for (u32 byte = 1; byte < 0x100; ++byte)
        all += char(byte);
    for (const CodePage page : {CodePage::CentralEuropean, CodePage::Cyrillic, CodePage::Western})
        CHECK(Utf8ToPage(PageToUtf8(all, page), page) == all);
}

TEST(codepage, letters)
{
    CHECK(CharacterOf(0xCF, CodePage::Cyrillic) == 0x041F);
    CHECK(CharacterOf(0xB8, CodePage::Cyrillic) == 0x0451);
    CHECK(CharacterOf(0xB3, CodePage::CentralEuropean) == 0x0142);
    CHECK(CharacterOf(0x80, CodePage::Western) == 0x20AC);
    CHECK(PageToUtf8("\xCF\xF0\xE8") == "\xD0\x9F\xD1\x80\xD0\xB8");
    CHECK(Utf8ToPage("\xD0\x9F\xD1\x80\xD0\xB8") == "\xCF\xF0\xE8");
}

TEST(codepage, what_a_page_lacks)
{
    CHECK(Utf8ToPage("caf\xC3\xA9") == "cafe");
    CHECK(Utf8ToPage("caf\xC3\xA9", CodePage::Western) == "caf\xE9");
    CHECK(Utf8ToPage("\xE2\x88\x92""5") == "-5");
    CHECK(Utf8ToPage("\xE4\xBD\xA0 \xF0\x9F\x98\x80") == "? ?");
}

TEST(codepage, a_text_of_the_page_stays)
{
    CHECK(Utf8ToPage("\xCF\xF0\xE8\xE2\xE5\xF2") == "\xCF\xF0\xE8\xE2\xE5\xF2");
    CHECK(Utf8ToPage("plain") == "plain");
    CHECK(Utf8ToPage("").empty());
    // Cut in the middle of a character, a form longer than it needs, half of a pair.
    for (const std::string_view bad : {"\xD0", "a\xE2\x88", "\xC0\xAF", "\xE0\x80\x80", "\xED\xA0\x80", "\xF5\x80\x80\x80"})
        CHECK(std::string_view(Utf8ToPage(bad)) == bad);
}

// A letter of two bytes, a sign of three, one of four, and a byte of an old text of Windows-1251 between them.
TEST(codepage, a_text_goes_by_characters)
{
    const std::string_view mixed = "a\xD0\x9F\xE2\x80\x94\xCF\xF0\x9F\x98\x80";
    const size_t ends[] = {1, 3, 6, 7, 11};
    const char32_t characters[] = {U'a', 0x041F, 0x2014, 0x041F, 0x1F600};

    size_t at = 0;
    for (size_t i = 0; i < std::size(ends); ++i)
    {
        const size_t begin = at;
        CHECK(CharacterAfter(mixed, at, CodePage::Utf8) == ends[i]);
        CHECK(NextCharacter(mixed, at, CodePage::Utf8) == characters[i] && at == ends[i]);
        CHECK(CharacterBefore(mixed, at, CodePage::Utf8) == begin);
    }
    CHECK(CharacterAfter(mixed, at, CodePage::Utf8) == at && CharacterBefore(mixed, 0, CodePage::Utf8) == 0);
    CHECK(CharacterCount(mixed, CodePage::Utf8) == std::size(ends));
    CHECK(CharacterCount(mixed, CodePage::Cyrillic) == mixed.size());
    CHECK(CharacterAfter(mixed, 1, CodePage::Cyrillic) == 2 && CharacterBefore(mixed, 3, CodePage::Cyrillic) == 2);

    const size_t whole[] = {0, 1, 1, 3, 3, 3, 6, 7, 7, 7, 7, 11, 11};
    for (size_t size = 0; size < std::size(whole); ++size)
        CHECK(WholeCharacters(mixed, size, CodePage::Utf8) == whole[size], "%zu", size);
    CHECK(WholeCharacters(mixed, 2, CodePage::Cyrillic) == 2);
}

TEST(codepage, a_text_begins_with_a_capital)
{
    CHECK(Capitalised("word", CodePage::Cyrillic) == "Word");
    CHECK(Capitalised("\xF1\xEB\xEE\xE2\xEE", CodePage::Cyrillic) == "\xD1\xEB\xEE\xE2\xEE");
    CHECK(Capitalised("\xC5\x82", CodePage::Utf8) == "\xC5\x81");
    // Words of a mod in UTF-8 in a game of another page.
    CHECK(Capitalised("\xD1\x81\xD0\xBB", CodePage::Cyrillic) == "\xD0\xA1\xD0\xBB");
    CHECK(Capitalised("", CodePage::Utf8).empty() && Capitalised("1 a", CodePage::Utf8) == "1 a");
}

// The pairs of cases as the invariant tables of Windows have them: upper and lower, for the bytes beyond ASCII.
TEST(codepage, cases_of_the_letters)
{
    const std::string_view rows[] = {
        "\x8A\x9A\x8C\x9C\x8D\x9D\x8E\x9E\x8F\x9F\xA3\xB3\xA5\xB9\xAA\xBA\xAF\xBF\xBC\xBE",
        "\x80\x90\x81\x83\x8A\x9A\x8C\x9C\x8D\x9D\x8E\x9E\x8F\x9F\xA1\xA2\xA3\xBC\xA5\xB4\xA8\xB8\xAA\xBA\xAF\xBF\xB2\xB3\xBD\xBE\xD7\xF7\xDF\xFF",
        "\x8A\x9A\x8C\x9C\x8E\x9E\x9F\xFF"};
    const CodePage pages[] = {CodePage::CentralEuropean, CodePage::Cyrillic, CodePage::Western};
    for (u32 i = 0; i < std::size(pages); ++i)
    {
        std::array<u8, 256> lower, upper;
        for (u32 byte = 0; byte < 256; ++byte)
            lower[byte] = upper[byte] = u8(byte);
        const auto pair = [&](const u8 high, const u8 low) { lower[high] = low, upper[low] = high; };
        for (u8 letter = 'A'; letter <= 'Z'; ++letter)
            pair(letter, letter + 0x20);
        for (u8 letter = 0xC0; letter <= 0xDE; ++letter)
            if (letter != 0xD7)
                pair(letter, letter + 0x20);
        for (size_t at = 0; at < rows[i].size(); at += 2)
            pair(rows[i][at], rows[i][at + 1]);
        for (u32 byte = 0; byte < 256; ++byte)
        {
            CHECK(u8(LowerOf(char(byte), pages[i])) == lower[byte]);
            CHECK(u8(UpperOf(char(byte), pages[i])) == upper[byte]);
        }
    }
}
