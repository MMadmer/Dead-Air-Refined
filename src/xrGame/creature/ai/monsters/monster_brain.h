// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a monster does: the root of its states and the first of its choices.
#pragma once

#include "creature/ai/monsters/state_choice.h"
#include "creature/ai/monsters/brain_flags.h"
#include "creature/ai/monsters/brain_plan.h"
#include "creature/ai/monsters/row_text.h"
#include "creature/ai/monsters/skills.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"

class CBaseMonster;
namespace Pack { struct Role; }

// A species as data: the states it has and the skills it chooses between.
struct BrainKind
{
    pcstr name;
    StateNode::Tree tree;
    std::span<const Skills::Row> rows;
    bool jumps{}; // its states send the body to jump
    std::span<const Skills::Row> round{}; // of its day, for one that rests at a home of its own
};

class CMonsterBrain : public CStateChoice
{
    using inherited = CStateChoice;

    const BrainKind& m_kind;
    StateTree m_tree;
    std::shared_ptr<const BrainPlan> m_plan;
    BrainFlags m_flags;

    // What the handlers of mods were last told of.
    const Skills::Skill* m_told_skill{};
    u16 m_told_enemy{u16(-1)};
    void tell_changes();

    // Makes the states as well: what a choice may name is asked of them.
    std::shared_ptr<const BrainPlan> read_plan(pcstr section, const shared_str& own);

public:
    CMonsterBrain(CBaseMonster* monster, const BrainKind& kind) : inherited(monster), m_kind(kind) {}

    // Makes the states and reads the skills: those of the species, over them [brain_<species>], over them the section
    // the monster names in its key `brain`.
    void load(pcstr section);

    // Once a think of a living monster.
    void update();

    const BrainKind& kind() const { return m_kind; }

    void force_script_state(EMonsterState state) { select_state(state); }
    void execute_script_state();

    // How a pack that it leads shares out the ways to an enemy.
    std::span<const Pack::Role> pack_roles() const { return m_plan->roles.items(); }

    BrainFlags& flags() { return m_flags; }
    // The row it goes by, null before the first one.
    pcstr skill() const { return m_skill ? m_skill->name.c_str() : nullptr; }

    // What a skill may ask of the monster (skills.h).
    bool holds(const Skills::Condition& condition) override;

protected:
    std::string_view name() const override { return {}; }
    std::span<const Skills::Row> rows() const override { return m_kind.rows; }
    void entered() override;
};
