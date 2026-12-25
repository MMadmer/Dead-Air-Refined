// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Common/object_interfaces.h"
#include "base/alife_abstract_registry.h"
#include "alife/map_location.h"
#include "xrCommon/xr_hash_map.h"

#include <functional>

// The map locations of one owner, in the order they were added: the maps draw them and a save writes them in it. A
// location is found by its name or by its object at once, whatever their number. A pointer to one is good until the
// next is added or removed: what outlives a function is the name.
class MapLocationList final : public ISerializable
{
public:
    MapLocationId Add(CMapLocation location);
    bool Remove(MapLocationId id);
    // Removes every location `predicate(location)` answers true for; it may change the ones it keeps.
    template <typename Predicate>
    size_t RemoveIf(Predicate&& predicate);

    CMapLocation* Find(MapLocationId id);
    // The first added of its type over the object.
    CMapLocation* Find(const shared_str& type, u16 object_id);
    // The first one over the object `predicate(location)` answers true for.
    template <typename Predicate>
    CMapLocation* FindOf(u16 object_id, Predicate&& predicate);

    size_t Size() const { return m_items.size(); }
    bool IsEmpty() const { return m_items.empty(); }

    auto begin() { return m_items.begin(); }
    auto end() { return m_items.end(); }
    auto begin() const { return m_items.begin(); }
    auto end() const { return m_items.end(); }

    // Of the locations only those that say they are to be saved.
    void save(IWriter& stream) override;
    void load(IReader& stream) override;

private:
    static constexpr u32 Nothing{u32(-1)};

    struct Slot
    {
        u32 place{Nothing}; // in m_items
        u32 next{Nothing}; // the slot of the object's next location; of a free slot, the next free one
        u32 generation{1};
    };

    void Release(const CMapLocation& location);

    xr_vector<CMapLocation> m_items;
    xr_vector<Slot> m_slots;
    xr_flat_hash_map<u16, u32> m_of_object; // the slot of an object's first location
    u32 m_free{Nothing};
    u32 m_added{};
};

using CMapLocationRegistry = CALifeAbstractRegistry<u16, MapLocationList>;

template <typename Predicate>
size_t MapLocationList::RemoveIf(Predicate&& predicate)
{
    u32 kept = 0;
    for (u32 place = 0; place < m_items.size(); ++place)
    {
        CMapLocation& location = m_items[place];
        if (predicate(location))
        {
            Release(location);
            continue;
        }
        m_slots[location.Id().slot()].place = kept;
        if (kept != place)
            m_items[kept] = std::move(location);
        ++kept;
    }
    const size_t removed = m_items.size() - kept;
    m_items.erase(m_items.begin() + kept, m_items.end());
    return removed;
}

template <typename Predicate>
CMapLocation* MapLocationList::FindOf(const u16 object_id, Predicate&& predicate)
{
    const auto first = m_of_object.find(object_id);
    if (first == m_of_object.end())
        return nullptr;

    for (u32 slot = first->second; slot != Nothing; slot = m_slots[slot].next)
    {
        CMapLocation& location = m_items[m_slots[slot].place];
        if (std::invoke(predicate, location))
            return &location;
    }
    return nullptr;
}
