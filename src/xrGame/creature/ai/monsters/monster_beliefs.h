// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the memories of a mutant have in common: how it holds its beliefs and what a creature looks like to it now.
#pragma once

#include "creature/ai/perception/beliefs.h"
#include "xrCore/Tuning.h"

class CEntityAlive;

namespace MonsterBeliefs
{
// configs\engine\beast_senses.ltx
struct Usual
{
    u32 reacquire; // ms
    float age_growth; // metres a second
    u32 foresight; // ms an enemy that has left its sight is taken to go on as he went

    void Read(const Tuning::Section& in)
    {
        in(reacquire, "reacquire");
        in(age_growth, "age_growth");
        in(foresight, "foresight");
    }
};
inline const Tuning::Table<Usual> usual{"engine_beast_belief"};

// The creature where it is, as of now.
Perception::Estimate present(const CEntityAlive& creature, Perception::Source source);
// The creature a belief is about; null when it is gone.
const CEntityAlive* creature(const Perception::Belief& belief);
// What is held about whoever has the id now.
const Perception::Belief* about(const Perception::Beliefs& beliefs, u16 id);
// Takes in a word of the creature.
void learn(Perception::Beliefs& beliefs, const CEntityAlive& creature, Perception::Estimate word);
} // namespace MonsterBeliefs
