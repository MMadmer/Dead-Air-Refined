// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Services.h"
#include "StartupProfile.h"

#include "xrCore/Threading/TaskManager.hpp"

#include <algorithm>

namespace xray::start
{
namespace
{
xr_string in_quotes(pcstr name) { return xr_string("'") + name + "'"; }

// A chain of needs that comes back to where it began. Every service of `stuck` needs another one of it.
xr_string circle(const std::span<const Host::Entry> entries, const xr_vector<u8>& stuck)
{
    xr_vector<size_t> way;
    size_t at = size_t(std::find(stuck.begin(), stuck.end(), 1) - stuck.begin());
    while (std::find(way.begin(), way.end(), at) == way.end())
    {
        way.push_back(at);
        at = *std::find_if(entries[at].needs.begin(), entries[at].needs.end(), [&](const u16 need) { return stuck[need]; });
    }
    xr_string text;
    for (auto step = std::find(way.begin(), way.end(), at); step != way.end(); ++step)
        text += in_quotes(entries[*step].service.name) + " needs ";
    return text + in_quotes(entries[at].service.name);
}
} // namespace

xr_string Host::build(const std::span<const Service> services)
{
    m_entries.clear();
    for (const Service& service : services)
        m_entries.push_back({service});

    const auto named = [this](pcstr name)
    {
        return std::find_if(m_entries.begin(), m_entries.end(),
            [=](const Entry& entry) { return !xr_strcmp(entry.service.name, name); });
    };
    for (auto entry = m_entries.begin(); entry != m_entries.end(); ++entry)
    {
        if (named(entry->service.name) != entry)
            return "two services are called " + in_quotes(entry->service.name);
        for (pcstr need : entry->service.needs)
        {
            if (!need)
                break;
            const auto found = named(need);
            if (found == m_entries.end())
                return in_quotes(entry->service.name) + " needs " + in_quotes(need) + ", which is no service";
            entry->needs.push_back(u16(found - m_entries.begin()));
        }
    }

    xr_vector<u8> stuck(m_entries.size(), 1);
    for (bool found = true; found;)
    {
        found = false;
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            if (stuck[i] && std::ranges::none_of(m_entries[i].needs, [&](const u16 need) { return stuck[need]; }))
            {
                stuck[i] = 0;
                found = true;
            }
        }
    }
    if (std::ranges::find(stuck, 1) != stuck.end())
        return circle(m_entries, stuck);
    return {};
}

bool Host::ready(const Entry& entry) const
{
    return entry.state == Entry::Waiting &&
        std::ranges::all_of(entry.needs, [this](const u16 need) { return m_entries[need].state == Entry::Up; });
}

// The next one of the lane that can start now, marked as starting.
Host::Entry* Host::take(const Lane lane)
{
    const auto next = std::ranges::find_if(m_entries,
        [&](const Entry& entry) { return entry.service.lane == lane && ready(entry); });
    if (next == m_entries.end())
        return nullptr;
    next->state = Entry::Starting;
    return &*next;
}

void Host::send_beside()
{
    while (Entry* entry = take(Lane::Beside))
        TaskScheduler->AddTask([this, entry] { run(*entry); });
}

void Host::run(Entry& entry)
{
    if (entry.service.start)
    {
        const StartupStage stage{entry.service.name, entry.service.lane == Lane::Beside};
        entry.service.start();
    }
    {
        std::lock_guard guard(m_lock);
        entry.state = Entry::Up;
        m_up.push_back(u16(&entry - m_entries.data()));
        // A machine of one processor thread has nobody to start a service beside the primary thread.
        if (TaskScheduler && TaskScheduler->GetWorkersCount() > 1)
            send_beside();
    }
    m_count.fetch_add(1, std::memory_order_release);
    m_count.notify_all();
}

void Host::start()
{
    for (;;)
    {
        const u32 seen = m_count.load(std::memory_order_acquire);
        Entry* next;
        bool under_way;
        {
            std::lock_guard guard(m_lock);
            if (m_up.size() == m_entries.size())
                return;
            under_way = std::ranges::any_of(m_entries, [](const Entry& entry) { return entry.state == Entry::Starting; });
            next = take(Lane::Primary);
            if (!next && !under_way)
                next = take(Lane::Beside);
        }
        if (next)
            run(*next);
        else
            m_count.wait(seen, std::memory_order_acquire);
    }
}

void Host::stop()
{
    for (; !m_up.empty(); m_up.pop_back())
    {
        Entry& entry = m_entries[m_up.back()];
        if (entry.service.stop)
            entry.service.stop();
        entry.state = Entry::Waiting;
    }
    m_count.store(0, std::memory_order_relaxed);
}
} // namespace xray::start
