// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/character_info_defs.h"

#include <span>

// The names of one list of a config, and what each of them thinks of each. A name is known by its place in the list: the
// places are in saves, and nothing changes them while the program runs.
class RelationTable
{
public:
    static constexpr int none = -1;

    // The line of the section is the list, `name, number, name, number` (the last may go without: 0); the section `relations`
    // has a row for each name.
    void read(const CInifile& ini, pcstr section, pcstr line, pcstr relations);
    // The list alone; false when there is none.
    bool read_list(const CInifile& ini, pcstr section, pcstr line);

    int size() const { return int(m_entries.size()); }
    int find(const shared_str& name) const;
    // Of a place that is not in the list: no name, 0.
    shared_str name(int index) const { return has(index) ? m_entries[index].name : shared_str(); }
    int number(int index) const { return has(index) ? m_entries[index].number : 0; }

    // For a rating, where a number is the value at which the step ends: the step the value stands on. The last has no end.
    int step(int value) const;
    // And the value at which a step begins: where the one before it ends.
    int begin_of(int step) const { return number(step - 1); }

    int relation(int from, int to) const { return has(from) && has(to) ? m_relations[from * size() + to] : 0; }
    void set_relation(int from, int to, int relation);
    // As the config has it, whatever a game has made of it.
    int first_relation(int from, int to) const { return has(from) && has(to) ? m_read[from * size() + to] : 0; }

    // What a game has made of it, and back to what the config says.
    struct Change
    {
        int from, to, relation;
    };
    xr_vector<Change> changes() const;
    void forget_changes() { m_relations = m_read; }

private:
    struct Entry
    {
        shared_str name;
        int number;
    };

    bool has(int index) const { return index >= 0 && index < size(); }

    xr_vector<Entry> m_entries;
    xr_vector<int> m_relations; // rows of `size` numbers
    xr_vector<int> m_read;      // the same, as the config has it
};

// Everybody who lives in the game's world, and what they think of each other before anything has happened.
class Factions
{
public:
    explicit Factions(const CInifile& ini);

    RelationTable communities, monsters; // the number is the team
    RelationTable ranks, reputations;

    // How much a community takes the troubles of one of its own to heart, 0 to 1.
    float sympathy(int community) const { return of(m_sympathy, community); }
    // What the rank of a person adds to the rating of whoever kills him.
    int kill_points(int rank) const { return of(m_kill_points, rank); }

private:
    template <typename T>
    static T of(const xr_vector<T>& list, int index)
    {
        return index >= 0 && size_t(index) < list.size() ? list[index] : T{};
    }

    xr_vector<float> m_sympathy;
    xr_vector<int> m_kill_points;
};

Factions& factions();
void read_factions();
void forget_factions();

// The communities of a save by name. The base game's records hold only their places in the list, and other data have another
// list. One that is absent now has a place behind the list, and what was thought of it lies there until it is back.
namespace SavedCommunities
{
void Write(xr_vector<u8>& payload);
// False when the payload is no good: nothing is changed then.
[[nodiscard]] bool Stage(std::span<const u8> payload);
// Another game: the communities think of each other what the config says.
void Clear();
// Where the community stands that had this place in the save.
[[nodiscard]] int PlaceNow(int saved);
} // namespace SavedCommunities

// The place of a creature's species among the monsters; one the config does not have is reported once.
int monster_community(const shared_str& species);

class CHARACTER_COMMUNITY
{
public:
    // Without `no_assert` a name the game does not have stops it.
    void set(const shared_str& id, bool no_assert = false);
    void set(CHARACTER_COMMUNITY_INDEX index) { m_index = index; }

    CHARACTER_COMMUNITY_ID id() const { return factions().communities.name(m_index); }
    CHARACTER_COMMUNITY_INDEX index() const { return m_index; }
    u8 team() const { return u8(factions().communities.number(m_index)); }

private:
    CHARACTER_COMMUNITY_INDEX m_index{NO_COMMUNITY_INDEX};
};

// A person's rating with the step it stands on.
template <RelationTable Factions::*Steps>
class CharacterRating
{
public:
    void set(int value)
    {
        m_value = value;
        m_index = (factions().*Steps).step(value);
    }

    shared_str id() const { return (factions().*Steps).name(m_index); }
    int index() const { return m_index; }
    int value() const { return m_value; }

private:
    int m_value{NO_RANK};
    int m_index{};
};

using CHARACTER_RANK = CharacterRating<&Factions::ranks>;
using CHARACTER_REPUTATION = CharacterRating<&Factions::reputations>;
static_assert(NO_RANK == NO_REPUTATION);
