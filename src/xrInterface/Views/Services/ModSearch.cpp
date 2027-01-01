// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/ModSearch.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"

namespace
{
struct ModsSearchData
{
    float name, tags, author, description, mistyped;
    u32 mistyped_from;
    void Read(const Tuning::Section& in)
    {
        in(name, "name");
        in(tags, "tags");
        in(author, "author");
        in(description, "description");
        in(mistyped, "mistyped");
        in(mistyped_from, "mistyped_from", 2);
    }
};
const Tuning::Table<ModsSearchData> g_mods_search{"engine_mods_search"};

// At most one substitution, insertion, deletion or swap of neighbours apart.
bool within_one_edit(std::u32string_view a, std::u32string_view b)
{
    if (a.size() > b.size())
        std::swap(a, b);
    if (b.size() - a.size() > 1)
        return false;
    size_t i = 0;
    while (i < a.size() && a[i] == b[i])
        ++i;
    if (i == a.size())
        return true;
    if (a.size() == b.size())
    {
        if (a.substr(i + 1) == b.substr(i + 1))
            return true;
        return i + 1 < a.size() && a[i] == b[i + 1] && a[i + 1] == b[i] && a.substr(i + 2) == b.substr(i + 2);
    }
    return a.substr(i) == b.substr(i + 1);
}

// How well a query word starts a word: 1 exactly, less with one typo, 0 not at all.
float match_word(std::u32string_view query, std::u32string_view word)
{
    if (word.starts_with(query))
        return 1.f;
    if (query.size() < g_mods_search->mistyped_from)
        return 0.f;
    for (size_t length = query.size() - 1; length <= query.size() + 1; ++length)
        if (length <= word.size() && within_one_edit(query, word.substr(0, length)))
            return g_mods_search->mistyped;
    return 0.f;
}

float match_field(std::u32string_view query, std::u32string_view field)
{
    float best = 0.f;
    for (const std::u32string_view word : ModSearch::Words(field))
    {
        best = std::max(best, match_word(query, word));
        if (best >= 1.f)
            break;
    }
    return best;
}
} // namespace

char32_t ModSearch::Fold(const char32_t character)
{
    if (character < 0x80)
        return isalnum(int(character)) ? char32_t(tolower(int(character))) : 0;
    if (character >= 0x10000)
        return character;
    const char16_t c = char16_t(character), lower = LowerOf(c);
    if (lower == u'\u0451')
        return U'\u0435';
    // A letter has another case, or belongs to an alphabet without cases: those lie behind the Latin ones and around the
    // block of the punctuation and the signs.
    const bool letter = lower != c || UpperOf(c) != c || c == u'\u00DF' || (c >= 0x370 && (c < 0x2000 || c >= 0x2C00));
    return letter ? lower : 0;
}

std::u32string ModSearch::Fold(const std::string_view text)
{
    std::u32string out;
    out.reserve(text.size());
    for (size_t at = 0; at < text.size();)
    {
        const char32_t folded = Fold(NextCharacter(text, at));
        out += folded ? folded : U' ';
    }
    return out;
}

xr_vector<std::u32string_view> ModSearch::Words(const std::u32string_view folded)
{
    xr_vector<std::u32string_view> words;
    for (size_t start = folded.find_first_not_of(U' '); start != folded.npos; start = folded.find_first_not_of(U' ', start))
    {
        const size_t end = std::min(folded.find(U' ', start), folded.size());
        words.push_back(folded.substr(start, end - start));
        start = end;
    }
    return words;
}

float ModSearch::Score(const xr_vector<std::u32string>& query, const Fields& fields)
{
    const ModsSearchData& worth = *g_mods_search;
    float total = 0.f;
    for (const std::u32string& word : query)
    {
        const float best = std::max({worth.name * match_field(word, fields.name),
            worth.tags * match_field(word, fields.tags), worth.author * match_field(word, fields.author),
            worth.description * match_field(word, fields.description)});
        if (best <= 0.f)
            return 0.f;
        total += best;
    }
    return total;
}
