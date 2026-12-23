// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The code pages of the game's texts (xrCore/Text/CodePage.h).
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrCore/Text/CodePage.h"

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
