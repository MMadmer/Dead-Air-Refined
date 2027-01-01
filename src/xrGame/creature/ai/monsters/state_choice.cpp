// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/state_choice.h"
#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/row_text.h"

void CStateChoice::read_skills(Skills::Overlay& overlay, xr_vector<Skills::Table>& tables) const
{
    inherited::read_skills(overlay, tables);

    Skills::Table table;
    const auto add = [this, &table](pcstr section, const Skills::Row& row) {
        Skills::Skill skill;
        xr_string mistake;
        if (!Skills::read(row, skill, mistake))
            Msg("! [%s] %s = %s: %s", section, row.name, row.words, mistake.c_str());
        else if (skill.state != u32(-1) && !has_state(skill.state))
            Msg("! [%s] %s = %s: the state is not among those to choose from here", section, row.name, row.words);
        else
            table.put(std::move(skill));
    };

    for (const Skills::Row& row : rows())
        add("built in", row);

    for (Skills::Overlay::Entry& entry : overlay.entries)
    {
        const std::string_view full = entry.row.name;
        const size_t dot = full.find('.');
        const bool below = dot != full.npos;
        if (name() != (below ? full.substr(0, dot) : std::string_view{}))
            continue;
        entry.taken = true;

        const pcstr own = below ? entry.row.name + dot + 1 : entry.row.name;
        if (!xr_strcmp(entry.row.words, "off"))
            table.remove(own);
        else
            add(entry.section, {own, entry.row.words});
    }
    tables.push_back(std::move(table));
}

void CStateChoice::take_skills(std::span<const Skills::Table>& tables)
{
    inherited::take_skills(tables);
    m_choice = Skills::Choice(tables.front());
    m_skill = nullptr;
    tables = tables.subspan(1);
}

void CStateChoice::initialize()
{
    inherited::initialize();
    m_choice.forget();
}

void CStateChoice::reset()
{
    inherited::reset();
    m_choice.forget();
}

void CStateChoice::execute()
{
    const Skills::Skill* const skill = m_choice.choose(*this, prev_substate, Device.dwTimeGlobal);
    if (!skill || skill->state == u32(-1))
        return;

    m_skill = skill;
    chosen(skill->state);
    select_state(skill->state);
    if (prev_substate != current_substate)
        entered();

    if (CState* state = get_state_current())
        state->execute();
    prev_substate = current_substate;
}

bool CStateChoice::holds(const Skills::Condition& condition) { return object->Brain->holds(condition); }

bool CStateChoice::can_begin(u32 state)
{
    CState* const candidate = get_state(state);
    return candidate && candidate->check_start_conditions();
}

bool CStateChoice::done()
{
    CState* const state = get_state_current();
    return !state || state->check_completion();
}
