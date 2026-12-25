// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/map_location_list.h"

#include <algorithm>

MapLocationId MapLocationList::Add(CMapLocation location)
{
    u32 slot = m_free;
    if (slot != Nothing)
        m_free = m_slots[slot].next;
    else
    {
        slot = u32(m_slots.size());
        R_ASSERT2(slot <= MapLocationId::MaxSlot, "Too many map locations");
        m_slots.emplace_back();
    }

    Slot& taken = m_slots[slot];
    taken.place = u32(m_items.size());
    taken.next = Nothing;

    const auto [first, is_first] = m_of_object.try_emplace(location.ObjectID(), slot);
    if (!is_first)
    {
        u32 last = first->second;
        while (m_slots[last].next != Nothing)
            last = m_slots[last].next;
        m_slots[last].next = slot;
    }

    location.m_id = {slot, taken.generation};
    location.m_number = ++m_added;
    return m_items.emplace_back(std::move(location)).Id();
}

bool MapLocationList::Remove(const MapLocationId id)
{
    const CMapLocation* location = Find(id);
    if (!location)
        return false;

    const u32 place = u32(location - m_items.data());
    Release(*location);
    m_items.erase(m_items.begin() + place);
    for (u32 moved = place; moved < m_items.size(); ++moved)
        m_slots[m_items[moved].Id().slot()].place = moved;
    return true;
}

// Gives the slot back for the next location, which gets another name with it. A slot that has no name left stays out of
// use.
void MapLocationList::Release(const CMapLocation& location)
{
    const u32 slot = location.Id().slot();
    Slot& released = m_slots[slot];

    const auto first = m_of_object.find(location.ObjectID());
    if (first->second != slot)
    {
        u32 previous = first->second;
        while (m_slots[previous].next != slot)
            previous = m_slots[previous].next;
        m_slots[previous].next = released.next;
    }
    else if (released.next != Nothing)
        first->second = released.next;
    else
        m_of_object.erase(first);

    released.place = Nothing;
    if (released.generation == MapLocationId::MaxGeneration)
        return;
    ++released.generation;
    released.next = m_free;
    m_free = slot;
}

CMapLocation* MapLocationList::Find(const MapLocationId id)
{
    if (!id || id.slot() >= m_slots.size())
        return nullptr;
    const Slot& slot = m_slots[id.slot()];
    return slot.place != Nothing && slot.generation == id.generation() ? &m_items[slot.place] : nullptr;
}

CMapLocation* MapLocationList::Find(const shared_str& type, const u16 object_id)
{
    return FindOf(object_id, [&](const CMapLocation& location) { return location.Type() == type; });
}

void MapLocationList::save(IWriter& stream)
{
    stream.w_u32(u32(std::ranges::count_if(m_items, &CMapLocation::Serializable)));
    for (const CMapLocation& location : m_items)
        if (location.Serializable())
            location.save(stream);
}

void MapLocationList::load(IReader& stream)
{
    for (u32 count = stream.r_u32(); count; --count)
        Add(CMapLocation::load(stream));
}
