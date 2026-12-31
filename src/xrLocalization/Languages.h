// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The languages of the game (docs/dead-air/LOCALIZATION.md): a language is a folder of configs\text with an optional
// language.ltx. This is the one place of the program that knows a language by its name.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Text/CodePage.h"

#include <array>
#include <optional>
#include <string_view>

namespace Localization
{
// The letters of the keyboard on the screen, small ones; 0: there is no key at the place.
struct Keyboard
{
    static constexpr int Rows = 4, Columns = 12;
    std::array<std::array<char32_t, Columns>, Rows> keys{};
    bool operator==(const Keyboard&) const = default;
};

struct Language
{
    xr_string folder;   // of configs\text; its identifier for g_language and for modules
    xr_string name;     // in the language itself and in UTF-8; empty: nobody has given it
    xr_string code{"en"};                 // BCP 47
    CodePage page{CodePage::Cyrillic};    // of its texts in the game
    xr_string base;                       // the folder whose text stands where this one has none
    xr_string font_prefix;                // the suffix of the font textures
    xr_string font;                       // gamedata\fonts\<font>.ttf: the letters the faces of the game lack
    Keyboard keyboard;                    // without keys: the one of the base is used
    bool described{};                     // language.ltx is there
    // Whether the options show it: a few texts of a mod in a folder without a description are no translation of the game.
    bool offered{};
};

// The language in use; before the texts are read, one without a folder.
const Language& current();
// A language by its folder: as it was found, or by what is known of the name alone when there is no such folder.
Language language(std::string_view folder);
// The languages the game has now, in the order of their folders.
const xr_vector<Language>& languages();
// In what order the languages are asked for a text: this one, its base and the base's own, then those of the game itself,
// then any other.
xr_vector<xr_string> order(std::string_view folder);
// That of the language in use.
const xr_vector<xr_string>& order();
// The folder of the language the game itself is written in: that of a text of a mod which names none.
std::string_view native();
// How the options call a language, in the page of the texts.
xr_string title(const Language& one);

// "1251", "windows-1251", "utf-8", in any case; none for what the game does not read.
std::optional<CodePage> page_named(std::string_view name);

// For the table of the strings. Looks through the folders and reads the descriptions.
void find_languages();
// `font_prefix`: what localization.ltx says of this very language; none when it names another one.
void choose(std::string_view folder, std::optional<std::string_view> font_prefix);
} // namespace Localization
