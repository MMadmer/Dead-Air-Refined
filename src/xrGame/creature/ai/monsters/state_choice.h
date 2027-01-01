// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A state that chooses between the states below it by its skills (skills.h).
#pragma once

#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/skills.h"

class CStateChoice : public CState, protected Skills::Chooser
{
    using inherited = CState;

public:
    using inherited::inherited;

    void read_skills(Skills::Overlay& overlay, xr_vector<Skills::Table>& tables) const override;
    void take_skills(std::span<const Skills::Table>& tables) override;
    void initialize() override;
    void reset() override;
    void execute() override;

protected:
    // What stands before the name of a skill in a config; empty for the choice of the monster itself.
    virtual std::string_view name() const = 0;
    virtual std::span<const Skills::Row> rows() const = 0;

    // The skill of this update is known, the state before it still runs.
    virtual void chosen(u32 /*state*/) {}
    // Another state than the one before begins its first update.
    virtual void entered() {}

    bool holds(const Skills::Condition& condition) override;
    bool can_begin(u32 state) final;
    bool done() final;

    Skills::Choice m_choice;
    const Skills::Skill* m_skill{}; // the one that runs, of a table as the choice itself
};
