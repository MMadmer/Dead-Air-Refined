// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The skills of the species of the game (skills.h). A config changes them by name.
#pragma once

#include "creature/ai/monsters/skills.h"

namespace BrainRows
{
using Rows = std::span<const Skills::Row>;

extern const Rows bloodsucker;
extern const Rows boar; // and the pseudogiant
extern const Rows burer;
extern const Rows cat; // and the snork
extern const Rows chimera;
extern const Rows controller;
extern const Rows dog;
extern const Rows flesh;
extern const Rows fracture;
extern const Rows poltergeist;
extern const Rows pseudodog;
extern const Rows psy_dog;
extern const Rows tushkano;
extern const Rows zombie;

// The choices below: "attack" and "rest".
extern const Rows attack;
extern const Rows rest;
extern const Rows poltergeist_rest;

// The round of a day, "round": of those who are about by day, and by night.
extern const Rows round_of_day;
extern const Rows round_of_night;

// The roles of an attack (pack.h), "squad".
extern const Rows pack;
} // namespace BrainRows
