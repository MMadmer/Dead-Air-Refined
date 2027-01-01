// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The creatures of the game as rows (creature_kind.h): the sections [engine_species_<species>] of
// configs\engine\species.ltx. A config changes them by name and makes others of them.
#pragma once

#include "creature/ai/monsters/row_text.h"

namespace CreatureRows
{
struct Species : RowText::Written
{
    std::string_view name{};
    std::string_view like{}; // the species it is but for its rows
    // A creature of that species is of this one when its section says so by a key: `key = word`.
    pcstr key{};
    std::string_view word{};
};

std::span<const Species> all();
const Species* find(std::string_view name);
} // namespace CreatureRows
