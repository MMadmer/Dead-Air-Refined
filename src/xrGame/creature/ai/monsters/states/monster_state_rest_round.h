// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The round of the day of a mutant that rests at a home of its own: to the den, to the water, to shelter, to carrion, by
// the hour (BrainRows::round_of_day, round_of_night). The rows of a config are "round.<name>".
#pragma once

#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_choice.h"

class CStateMonsterRestRound : public CStateChoice
{
    using inherited = CStateChoice;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    // Unlike other choices it remembers from round to round when it was last done with a place, for as long as it lives.
    void initialize() override { CState::initialize(); }
    void reset() override { CState::reset(); }
    void reinit() override
    {
        CState::reinit();
        m_choice.forget();
    }
    bool check_start_conditions() override;
    bool check_completion() override;

protected:
    std::string_view name() const override { return "round"; }
    std::span<const Skills::Row> rows() const override;
};

// It walks to one of the places of its home and stays there for a while.
class CStateMonsterRestAtPlace : public CState
{
    using inherited = CState;

    const HomePlace m_kind;
    CMonsterHome::Spot m_spot{};
    TTime m_longest_walk{}; // ms
    bool m_over{};

    bool is_there() const;

public:
    CStateMonsterRestAtPlace(CBaseMonster* monster, const HomePlace kind) : inherited(monster), m_kind(kind) {}
    static std::span<const StateNode> tree();

    void initialize() override;
    void execute() override;
    void reselect_state() override;
    void setup_substates() override;
    bool check_start_conditions() override;
    bool check_completion() override { return m_over; }
};

template <HomePlace kind>
class CStateMonsterRestAt final : public CStateMonsterRestAtPlace
{
public:
    explicit CStateMonsterRestAt(CBaseMonster* monster) : CStateMonsterRestAtPlace(monster, kind) {}
};
