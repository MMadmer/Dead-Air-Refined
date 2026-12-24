// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the memories of a mutant have in common: how it holds its beliefs and what a creature looks like to it now.
#pragma once

#include "ai/perception/beliefs.h"

class CEntityAlive;

namespace MonsterBeliefs
{
// A mutant doubts nothing: the newest word counts. An estimate gets a metre worse each second, without end.
inline constexpr Perception::BeliefRules newest_wins{u32(-1), 1000, 1.f, flt_max};
// How long it takes an enemy that has left its sight to go on as he went.
inline constexpr u32 foresight_ms = 1500;

// The creature where it is, as of now.
Perception::Estimate present(const CEntityAlive& creature, Perception::Source source);
// The creature a belief is about; null when it is gone.
const CEntityAlive* creature(const Perception::Belief& belief);
} // namespace MonsterBeliefs
