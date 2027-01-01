// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/relations.h"

#include "base/factions.h"

namespace
{
int goodwill_of(const xr_flat_hash_map<u64, int>& records, u64 key)
{
    const auto found = records.find(key);
    return found != records.end() ? found->second : 0;
}

using RelationRecords = xr_vector<std::pair<u64, int>>;

// By the owner, then by the other: a community's number may be below 0.
RelationRecords in_order(const xr_flat_hash_map<u64, int>& records)
{
    RelationRecords sorted(records.begin(), records.end());
    std::ranges::sort(sorted, {}, [](const auto& record) { return record.first ^ 0x80000000u; });
    return sorted;
}
} // namespace

int Relations::person(u16 from, u16 to) const { return goodwill_of(m_people, key(from, to)); }
int Relations::community(int from, u16 to) const { return goodwill_of(m_communities, key(to, from)); }

void Relations::clear()
{
    m_people.clear();
    m_communities.clear();
}

void Relations::forget(u16 id)
{
    erase([id](u16 other) { return other == id; });
}

xr_vector<u16> Relations::owners() const
{
    xr_vector<u16> ids;
    for (const auto* records : {&m_people, &m_communities})
    {
        for (const auto& record : *records)
            ids.push_back(owner(record.first));
    }
    std::ranges::sort(ids);
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

// The number of the owners, then for each: his id, whom he thinks of with the goodwill, and the communities with theirs.
void Relations::save(IWriter& stream)
{
    const RelationRecords people = in_order(m_people), communities = in_order(m_communities);
    const xr_vector<u16> all = owners();
    stream.w_u32(u32(all.size()));
    auto person = people.begin();
    auto community = communities.begin();
    for (const u16 id : all)
    {
        const auto not_his = [id](const auto& record) { return owner(record.first) != id; };
        stream.w_u16(id);
        const auto people_end = std::find_if(person, people.end(), not_his);
        stream.w_u32(u32(people_end - person));
        for (; person != people_end; ++person)
        {
            stream.w_u16(u16(other(person->first)));
            stream.w_s32(person->second);
        }
        const auto communities_end = std::find_if(community, communities.end(), not_his);
        stream.w_u32(u32(communities_end - community));
        for (; community != communities_end; ++community)
        {
            stream.w_s32(other(community->first));
            stream.w_s32(community->second);
        }
    }
}

void Relations::load(IReader& stream)
{
    clear();
    for (u32 owners = stream.r_u32(); owners; --owners)
    {
        const u16 id = stream.r_u16();
        for (u32 count = stream.r_u32(); count; --count)
        {
            const u16 to = stream.r_u16();
            set_person(id, to, stream.r_s32());
        }
        for (u32 count = stream.r_u32(); count; --count)
        {
            const int from = SavedCommunities::PlaceNow(stream.r_s32());
            set_community(from, id, stream.r_s32());
        }
    }
}
