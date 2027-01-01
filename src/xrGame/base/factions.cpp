// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/factions.h"

#include "base/save_bytes.h"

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

bool RelationTable::read_list(const CInifile& ini, pcstr section, pcstr line)
{
    if (!ini.line_exist(section, line) || !ini.r_string(section, line))
    {
        Msg("! [%s] has no line '%s'", section, line);
        return false;
    }
    const pcstr list = ini.r_string(section, line);
    const int count = _GetItemCount(list);
    for (int i = 0; i < count; i += 2)
    {
        string256 name;
        if (_GetItem(list, i, name)[0])
            m_entries.push_back({name, integer_of(list, i + 1)});
    }
    return true;
}

void RelationTable::read(const CInifile& ini, pcstr section, pcstr line, pcstr relations)
{
    if (!read_list(ini, section, line))
        return;
    m_relations.resize(m_entries.size() * m_entries.size());
    for_each_row(ini, relations, *this, [this](int from, pcstr numbers)
    {
        for (int to = 0; to < size(); ++to)
            m_relations[from * size() + to] = integer_of(numbers, to);
    });
    m_read = m_relations;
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

xr_vector<RelationTable::Change> RelationTable::changes() const
{
    xr_vector<Change> changes;
    for (int i = 0; i < int(m_relations.size()); ++i)
    {
        if (m_relations[i] != m_read[i])
            changes.push_back({i / size(), i % size(), m_relations[i]});
    }
    return changes;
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

namespace SavedCommunities
{
namespace
{
constexpr u32 most_communities = 4096;

xr_vector<shared_str> s_absent;                  // they stand behind the list in this order
xr_vector<RelationTable::Change> s_of_absent;    // relations with one of them at least
xr_vector<int> s_places;                         // of the communities of the loaded save; empty when none has moved
} // namespace

// The names, each with its length in front; then the relations a game has changed: two places in these names and the number.
void Write(xr_vector<u8>& payload)
{
    if (!g_factions)
        return;
    const RelationTable& list = g_factions->communities;
    SaveBytes::Writer writer(payload);
    const auto name = [&writer](const shared_str& text) {
        writer.write(u8(text.size()));
        writer.write(std::span(reinterpret_cast<const u8*>(text.c_str()), text.size()));
    };
    writer.write(u32(list.size()) + u32(s_absent.size()));
    for (int i = 0; i < list.size(); ++i)
        name(list.name(i));
    for (const shared_str& absent : s_absent)
        name(absent);

    xr_vector<RelationTable::Change> changes = list.changes();
    changes.insert(changes.end(), s_of_absent.begin(), s_of_absent.end());
    writer.write(u32(changes.size()));
    for (const auto& [from, to, relation] : changes)
    {
        writer.write(u16(from));
        writer.write(u16(to));
        writer.write(s32(relation));
    }
}

bool Stage(const std::span<const u8> payload)
{
    if (!g_factions)
        return false;
    RelationTable& list = g_factions->communities;
    SaveBytes::Reader reader(payload);
    const u32 count = reader.read<u32>();
    if (count > most_communities)
        return false;

    xr_vector<shared_str> absent;
    xr_vector<int> places;
    bool moved = false;
    for (u32 i = 0; i < count; ++i)
    {
        const std::span<const u8> letters = reader.bytes(reader.read<u8>());
        if (letters.empty())
            return false;
        string256 text{};
        std::memcpy(text, letters.data(), letters.size());
        const shared_str name = text;
        int place = list.find(name);
        if (place == RelationTable::none)
        {
            place = list.size() + int(absent.size());
            absent.push_back(name);
        }
        moved |= place != int(i);
        places.push_back(place);
    }

    xr_vector<RelationTable::Change> changes(std::min<size_t>(reader.read<u32>(), payload.size()));
    for (RelationTable::Change& change : changes)
    {
        const u16 from = reader.read<u16>(), to = reader.read<u16>();
        change.relation = reader.read<s32>();
        if (from >= count || to >= count)
            return false;
        change.from = places[from];
        change.to = places[to];
    }
    if (!reader.good() || !reader.finished())
        return false;

    Clear();
    s_absent = std::move(absent);
    if (moved)
        s_places = std::move(places);
    for (const RelationTable::Change& change : changes)
    {
        if (change.from < list.size() && change.to < list.size())
            list.set_relation(change.from, change.to, change.relation);
        else
            s_of_absent.push_back(change);
    }
    return true;
}

void Clear()
{
    if (g_factions)
        g_factions->communities.forget_changes();
    s_absent.clear();
    s_of_absent.clear();
    s_places.clear();
}

int PlaceNow(const int saved) { return saved >= 0 && size_t(saved) < s_places.size() ? s_places[saved] : saved; }
} // namespace SavedCommunities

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
