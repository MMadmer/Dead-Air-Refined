// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The creatures of the game as rows (creature_kind.h). A config changes them by name and makes others of them.
#pragma once

#include "row_text.h"

namespace CreatureRows
{
struct Species
{
    std::string_view name;
    std::span<const RowText::Row> rows;
    std::string_view like{}; // the species it is but for its rows
};

std::span<const Species> all();
const Species* find(std::string_view name);
} // namespace CreatureRows
