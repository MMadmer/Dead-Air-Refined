// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Store.h"

#include <algorithm>

namespace effects
{
void Store::begin_round()
{
    m_slots = 0;
    m_behind = behind;
    m_grown = false;
    // In the order of their names: effects that keep the same share their code whatever order they name it in.
    std::ranges::sort(m_entries, {}, &Entry::name);
    for (Entry& entry : m_entries)
    {
        u32& next = entry.needed && !entry.fixed ? m_slots : m_behind;
        entry.slot = next;
        next += entry.type.width;
        entry.now_needed = entry.now_fixed = false;
    }
}

bool Store::end_round()
{
    bool same = !m_grown;
    for (Entry& entry : m_entries)
    {
        same &= entry.needed == entry.now_needed && entry.fixed == entry.now_fixed;
        entry.needed = entry.now_needed;
        entry.fixed = entry.now_fixed;
    }
    return same;
}

Store::Entry* Store::find(const std::string_view name)
{
    const auto found = std::ranges::find(m_entries, name, &Entry::name);
    return found == m_entries.end() ? nullptr : &*found;
}

Store::Entry& Store::declare(const std::string& name, const Type type)
{
    if (Entry* const known = find(name))
    {
        m_grown |= known->type != type;
        known->type = type;
        return *known;
    }
    m_grown = true;
    Entry& made = m_entries.emplace_back();
    made.name = name;
    made.type = type;
    made.slot = m_behind;
    m_behind += type.width;
    return made;
}

Store::Entry* Store::at_slot(const u32 slot)
{
    const auto found = std::ranges::find_if(m_entries, [&](const Entry& e) { return slot >= e.slot && slot < e.slot + e.type.width; });
    return found == m_entries.end() ? nullptr : &*found;
}

Layout Store::layout() const
{
    Layout made;
    for (const Entry& entry : m_entries)
        if (entry.slot < behind)
            made.entries.push_back({entry.name, entry.type, entry.slot});
    made.slots = m_slots;
    return made;
}
} // namespace effects
