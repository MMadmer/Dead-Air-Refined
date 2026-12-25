// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/factions.h"

namespace
{
std::unique_ptr<Factions> g_factions;

// Of an item that is not in the list: 0.
int integer_of(pcstr list, int place)
{
    string256 item;
    return atoi(_GetItem(list, place, item));
}

// Calls `row(place, numbers)` for the line of every name in the list. What the section lacks and what it has too much is
// reported: an absent row is one of zeros.
template <typename Row>
void for_each_row(const CInifile& ini, pcstr section, const RelationTable& names, Row&& row)
{
    if (!ini.section_exist(section))
    {
        Msg("! There is no section [%s]", section);
        return;
    }
    xr_vector<bool> met(names.size());
    for (const CInifile::Item& line : ini.r_section(section).Data)
    {
        const int index = names.find(line.first);
        if (index == RelationTable::none)
        {
            Msg("! [%s] has a line of %s, whom no list names: left out", section, line.first.c_str());
            continue;
        }
        met[index] = true;
        if (line.second)
            row(index, line.second.c_str());
    }
    for (int i = 0; i < names.size(); ++i)
    {
        if (!met[i])
            Msg("! [%s] has no line of %s", section, names.name(i).c_str());
    }
}
} // namespace

void RelationTable::read(const CInifile& ini, pcstr section, pcstr line, pcstr relations)
{
    if (!ini.line_exist(section, line) || !ini.r_string(section, line))
    {
        Msg("! [%s] has no line '%s'", section, line);
        return;
    }
    const pcstr list = ini.r_string(section, line);
    const int count = _GetItemCount(list);
    for (int i = 0; i < count; i += 2)
    {
        string256 name;
        if (_GetItem(list, i, name)[0])
            m_entries.push_back({name, integer_of(list, i + 1)});
    }

    m_relations.resize(m_entries.size() * m_entries.size());
    for_each_row(ini, relations, *this, [this](int from, pcstr numbers)
    {
        for (int to = 0; to < size(); ++to)
            m_relations[from * size() + to] = integer_of(numbers, to);
    });
}

int RelationTable::find(const shared_str& name) const
{
    const auto found = std::ranges::find(m_entries, name, &Entry::name);
    return found != m_entries.end() ? int(found - m_entries.begin()) : none;
}

int RelationTable::step(int value) const
{
    const auto found = std::ranges::find_if(m_entries, [value](const Entry& entry) { return value < entry.number; });
    return found != m_entries.end() ? int(found - m_entries.begin()) : size() - 1;
}

void RelationTable::set_relation(int from, int to, int relation)
{
    if (has(from) && has(to))
        m_relations[from * size() + to] = relation;
}

Factions::Factions(const CInifile& ini)
{
    communities.read(ini, "game_relations", "communities", "communities_relations");
    ranks.read(ini, "game_relations", "rating", "rank_relations");
    reputations.read(ini, "game_relations", "reputation", "reputation_relations");
    monsters.read(ini, "monster_communities", "communities", "monster_relations");

    m_sympathy.resize(communities.size());
    for_each_row(ini, "communities_sympathy", communities, [this](int index, pcstr numbers)
    {
        string256 item;
        m_sympathy[index] = float(atof(_GetItem(numbers, 0, item)));
    });
    m_kill_points.resize(ranks.size());
    for_each_row(ini, "rank_kill_points", ranks, [this](int index, pcstr numbers)
    {
        m_kill_points[index] = integer_of(numbers, 0);
    });
}

Factions& factions()
{
    VERIFY(g_factions);
    return *g_factions;
}

void read_factions() { g_factions = std::make_unique<Factions>(*pSettings); }
void forget_factions() { g_factions.reset(); }

int monster_community(const shared_str& species)
{
    const int index = factions().monsters.find(species);
    static xr_vector<shared_str> reported;
    if (index == RelationTable::none && reported.size() < 64 && std::ranges::find(reported, species) == reported.end())
    {
        reported.push_back(species);
        Msg("! [monster_communities] has no %s: the line 'species' of a creature is missing or misspelled", species.c_str());
    }
    return index;
}

void CHARACTER_COMMUNITY::set(const shared_str& id, bool no_assert)
{
    m_index = factions().communities.find(id);
    R_ASSERT3(no_assert || m_index != NO_COMMUNITY_INDEX, "there is no such community", id.c_str());
}
