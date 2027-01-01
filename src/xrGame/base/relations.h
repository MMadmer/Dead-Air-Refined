// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Common/object_interfaces.h"
#include "xrCommon/xr_hash_map.h"

// What people have come to think of each other, and communities of people, by the ids of the people. Whoever is not in it
// is thought nothing of: 0. Of the main thread.
class Relations : public ISerializable
{
public:
    int person(u16 from, u16 to) const;
    int community(int from, u16 to) const;
    void set_person(u16 from, u16 to, int goodwill) { m_people[key(from, to)] = goodwill; }
    void set_community(int from, u16 to, int goodwill) { m_communities[key(to, from)] = goodwill; }

    void clear();
    // Everything about one person, and what he thinks of others.
    void forget(u16 id);
    // What those `is_one(id)` answers true for think of anybody, and anybody of them; what communities think of them stays.
    template <typename One>
    void forget_people(One&& is_one)
    {
        erase_if(m_people, [&](const auto& record) { return is_one(owner(record.first)) || is_one(u16(other(record.first))); });
    }
    // The same for everybody `is_known(id)` answers false for; answers how much was dropped.
    template <typename Known>
    size_t keep(Known&& is_known);

    size_t size() const { return m_people.size() + m_communities.size(); }
    // The people the records of a save are of, in order.
    xr_vector<u16> owners() const;

    void save(IWriter& stream) override;
    void load(IReader& stream) override;

private:
    // The owner of a record in a save is the first of the two: a person remembers what communities think of him.
    static u64 key(u16 owner, int other) { return u64(owner) << 32 | u32(other); }
    static u16 owner(u64 key) { return u16(key >> 32); }
    static int other(u64 key) { return int(u32(key)); }

    template <typename Gone>
    size_t erase(Gone&& is_gone);

    xr_flat_hash_map<u64, int> m_people;
    xr_flat_hash_map<u64, int> m_communities;
};

template <typename Gone>
size_t Relations::erase(Gone&& is_gone)
{
    const size_t before = size();
    erase_if(m_people, [&](const auto& record) { return is_gone(owner(record.first)) || is_gone(u16(other(record.first))); });
    erase_if(m_communities, [&](const auto& record) { return is_gone(owner(record.first)); });
    return before - size();
}

template <typename Known>
size_t Relations::keep(Known&& is_known)
{
    return erase([&](u16 id) { return !is_known(id); });
}
