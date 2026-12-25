// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The minds a creature may have: its states and the skills it chooses between. Most are nothing but those; the others
// have a brain of their own (dog_brain.h, burer_brain.h, ...).
#pragma once

#include "creature/ai/monsters/monster_brain.h"

class CBaseMonster;
struct StateNode;

namespace Brains
{
bool known(std::string_view mind);
// The mind of its kind; one that only another creature can have gives way to the plainest.
xr_unique_ptr<CMonsterBrain> make(const shared_str& mind, CBaseMonster& monster);

// The states every monster can have: what a skill of a config may name for a species that has none of its own there.
std::span<const StateNode> common_states();
// Those and the obedience to a controller, for a species that a controller can take.
std::span<const StateNode> controlled_states();
} // namespace Brains
