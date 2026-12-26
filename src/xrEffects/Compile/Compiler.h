// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Library.h"

#include "xrEffects/Effect/Effect.h"

#include <memory>

namespace effects
{
// What is drawn of a particle by each kind of renderer, with what it is when nothing else is said.
std::span<const Standard> record_of(Shown shown);

// Null when there is something wrong with it; `problems` says what.
std::unique_ptr<Effect> compile(const Block& text, const std::string& file, const Library& library, std::vector<Problem>& problems);
} // namespace effects
