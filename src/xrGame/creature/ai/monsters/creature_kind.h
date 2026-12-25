// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature is, as rows of data. The rows of the engine (creature_rows.h) come first, the ones of a config go
// over them: the section [creature_<species>] for every creature of the species, and the section that the key
// "creature" of a monster's section names for that one alone. Such a section may begin with the rows of others instead:
//
//   like = <a species, or a section of rows>
//
// The key may name a species as well. So the class of a monster's section is what the scripts and the factory of
// objects take the creature for, and what it is may be all its own.
//
// The rows themselves: motion_set.h, creature_moves.h and creature_traits.h.
#pragma once

#include "creature/ai/monsters/creature_moves.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/motion_set.h"

namespace RowText { struct Row; }

struct CreatureKind
{
    MotionSet motions;
    CreatureMoves moves;
    CreatureTraits traits;

    CreatureKind(std::string_view species, const shared_str& section);

private:
    void take(std::string_view name, u32 depth);
    void take_section(const shared_str& section);
    void read(pcstr from, const RowText::Row& row);
};

// What the creatures of a section are; read once and kept in its place.
const CreatureKind& creature_kind(std::string_view species, const shared_str& section);
