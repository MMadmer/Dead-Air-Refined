// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/spawn_queue.h"

bool SpawnQueue::Awaits(const u16 id) const
{
    return std::ranges::any_of(m_waiting, [id](const Waiting& it) { return it.spawn.id == id; });
}

void SpawnQueue::Add(const SpawnNotice& spawn, const Asked& asked, const u32 now)
{
    std::erase_if(m_waiting, [&spawn](const Waiting& it) { return it.spawn.id == spawn.id; });
    m_waiting.push_back({ spawn, asked, now, m_places++ });
}

void SpawnQueue::Order(const Fvector& eye, const u32 now)
{
    // The units: whoever is held by one that waits belongs to the unit of that one.
    std::ranges::sort(m_waiting, {}, [](const Waiting& it) { return it.spawn.id; });
    const auto holder_of = [this](const Waiting& it) -> const Waiting*
    {
        const auto found = std::ranges::lower_bound(m_waiting, it.entity.holder, {},
            [](const Waiting& other) { return other.spawn.id; });
        return found != m_waiting.end() && found->spawn.id == it.entity.holder ? &*found : nullptr;
    };

    m_units.clear();
    for (Waiting& it : m_waiting)
    {
        const Waiting* root = &it;
        it.depth = 0;
        while (const Waiting* const holder = holder_of(*root))
        {
            root = holder;
            if (++it.depth < m_waiting.size())
                continue;
            root = &it; // they hold one another
            it.depth = 0;
            break;
        }
        it.unit = u32(root - m_waiting.data());
        if (root == &it)
            m_units.push_back({ it.unit, it.place, it.since, true });
    }
    for (Waiting& it : m_waiting)
    {
        const auto unit = std::ranges::lower_bound(m_units, it.unit, {}, &Unit::root);
        it.unit = u32(unit - m_units.begin());
        unit->since = std::min(unit->since, it.since);
        unit->due = unit->due && it.entity.ready;
    }

    // Their turns.
    for (Unit& unit : m_units)
    {
        const u32 waited = now - unit.since;
        unit.due = unit.due || waited >= g_spawn_pace->patience;
        unit.distance = eye.distance_to(m_waiting[unit.root].entity.position) - g_spawn_pace->haste * float(waited);
        unit.first = unit.place;
    }
    for (u32 i = 0; i < m_units.size(); ++i)
    {
        const u16 squad = m_waiting[m_units[i].root].entity.squad;
        if (squad == Nobody)
            continue;
        for (u32 j = 0; j < i; ++j)
        {
            Unit& mate = m_units[j];
            if (m_waiting[mate.root].entity.squad != squad)
                continue;
            Unit& unit = m_units[i];
            unit.distance = mate.distance = std::min(unit.distance, mate.distance);
            unit.first = mate.first = std::min(unit.first, mate.first);
        }
    }
    std::ranges::sort(m_waiting, {}, [this](const Waiting& it)
    {
        const Unit& unit = m_units[it.unit];
        return std::tuple{ !unit.due, unit.distance, unit.first, unit.place, it.depth, it.place };
    });
}

std::span<const SpawnNotice> SpawnQueue::Next()
{
    if (m_waiting.empty() || !m_units[m_waiting.front().unit].due)
        return {};
    return Take(m_waiting.front().unit);
}

std::span<const SpawnNotice> SpawnQueue::UnitOf(const u16 id)
{
    const auto found = std::ranges::find(m_waiting, id, [](const Waiting& it) { return it.spawn.id; });
    return found != m_waiting.end() ? Take(found->unit) : std::span<const SpawnNotice>{};
}

std::span<const SpawnNotice> SpawnQueue::Take(const u32 unit)
{
    const auto belongs = [unit](const Waiting& it) { return it.unit == unit; };
    const auto first = std::ranges::find_if(m_waiting, belongs);
    const auto last = std::find_if_not(first, m_waiting.end(), belongs);
    m_taken.clear();
    for (auto it = first; it != last; ++it)
        m_taken.push_back(it->spawn);
    m_waiting.erase(first, last);
    return m_taken;
}
