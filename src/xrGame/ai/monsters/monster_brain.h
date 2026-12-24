// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a monster does: the root of its states and the first of its choices.
#pragma once

#include "state_choice.h"

// A species as data: the states it has and the skills it chooses between.
struct BrainKind
{
    pcstr name;
    StateNode::Tree tree;
    std::span<const Skills::Row> rows;
};

class CMonsterBrain : public CStateChoice
{
    using inherited = CStateChoice;

    const BrainKind& m_kind;
    StateTree m_tree;

public:
    CMonsterBrain(CBaseMonster* monster, const BrainKind& kind) : inherited(monster), m_kind(kind) {}

    // Makes the states and reads the skills: those of the species, over them [brain_<species>], over them the section
    // the monster names in its key `brain`.
    using inherited::load;
    void load(pcstr section);

    // Once a think of a living monster.
    void update();

    void force_script_state(EMonsterState state) { select_state(state); }
    void execute_script_state();

    // What a skill may ask of the monster (skills.h).
    bool holds(Skills::Word word, float value) override;

protected:
    std::string_view name() const override { return {}; }
    std::span<const Skills::Row> rows() const override { return m_kind.rows; }
};
