// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The Mod Browser's search (docs/dead-air/MOD_CATALOG.md 14): every word of the query must match
// the start of a word of the name, the author, the tags or the description; a word of five
// letters or more may carry one typo; case and ё/е do not matter; the name weighs most. The text given is in the page
// of the game's texts, where the edit box types it.

namespace ModSearch
{
// The letter in lower case, ё as е, or the digit; 0 for any other character.
char32_t Fold(char32_t character);
// Everything that is not a letter or a digit is a space.
std::u32string Fold(std::string_view text);

// The words of a folded text.
xr_vector<std::u32string_view> Words(std::u32string_view folded);

struct Fields
{
    std::u32string name, author, tags, description; // folded
};

// 0 when some word of the query matches nothing; otherwise the higher, the better the match.
float Score(const xr_vector<std::u32string>& query, const Fields& fields);
} // namespace ModSearch
