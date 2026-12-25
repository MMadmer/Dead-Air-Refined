// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The mind of a species as its rows and the config give it (monster_brain.h makes a monster of it).
#pragma once

#include "creature/ai/monsters/pack.h"
#include "creature/ai/monsters/skills.h"
#include "creature/ai/monsters/state_tree.h"

// What all the monsters of a species share that name the same section of their own: read once, never changed.
struct BrainPlan
{
    xr_vector<StateNode> states; // below the root
    xr_vector<Skills::Table> tables; // of the choices, the root's the last
    Pack::Roles roles;
};

// When the settings go or change: the plans of the monsters that come after it are read anew.
void forget_brain_plans();
