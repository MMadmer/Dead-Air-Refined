// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/creature_rows.h"
#include "creature/ai/monsters/row_text.h"

#include <algorithm>

using namespace std::string_view_literals;

namespace CreatureRows
{
namespace
{
constexpr pcstr beginning = "engine_species_";

Species read(const Tuning::Section& in)
{
    Species species;
    species.name = species.keep(in.name().c_str() + xr_strlen(beginning));
    in.each([&species](pcstr name, pcstr words) {
        const std::string_view row = name;
        if (row == "like"sv)
            species.like = species.keep(words);
        else if (row == "told_by"sv)
        {
            std::string_view word = words;
            species.key = species.keep(RowText::next(word, ','));
            species.word = species.keep(word);
        }
        else
            species.add(name, words);
    });
    return species;
}

struct Known
{
    xr_vector<Species> species;

    void Read(const Tuning::Section& in)
    {
        in.each_beside(beginning, [this](const Tuning::Section& own) { species.push_back(read(own)); });
    }
};
const Tuning::Table<Known> g_known{"engine_species"};
} // namespace

std::span<const Species> all() { return g_known->species; }

const Species* find(std::string_view name)
{
    const auto found = std::ranges::find(g_known->species, name, &Species::name);
    return found == g_known->species.end() ? nullptr : &*found;
}
} // namespace CreatureRows
