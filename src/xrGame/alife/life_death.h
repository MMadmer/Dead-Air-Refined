// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The one way out of life for those the player does not see (LIFE.md, 6): the object dies as an online one does, with
// its callbacks and its things, a body stays where it fell, and old bodies nobody asks for go.
#pragma once

#include "xrLife/Intents.h"

class CSE_ALifeCreatureAbstract;

namespace LifeDeath
{
// Of a creature that is not online. False when it may not be killed now.
bool Kill(CSE_ALifeCreatureAbstract& creature, u16 killer, life::Cause cause, bool leaves_body);
// Lets the oldest go of what lies beyond the limits of the rules; once a day of the game and after a leap. A small step
// a call: true while there is more to do.
bool ClearBodies(const life::Rules& rules, const life::State& state);
// Whether somebody remembers this death.
[[nodiscard]] bool Remembered(CSE_ALifeCreatureAbstract& creature, const life::State& state);
} // namespace LifeDeath
