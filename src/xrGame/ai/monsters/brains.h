// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The species that are nothing but their states and their skills. Those with a mind of their own have a brain beside
// their class (dog_brain.h, burer_brain.h, ...).
#pragma once

#include "monster_brain.h"

namespace Brains
{
extern const BrainKind boar;
extern const BrainKind cat;
extern const BrainKind chimera;
extern const BrainKind flesh;
extern const BrainKind fracture;
extern const BrainKind pseudodog;
extern const BrainKind pseudogigant;
extern const BrainKind tushkano;

// The states every monster can have: what a skill of a config may name for a species that has none of its own there.
std::span<const StateNode> common_states();
// Those and the obedience to a controller, for a species that a controller can take.
std::span<const StateNode> controlled_states();
} // namespace Brains
