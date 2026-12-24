// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "WorkQueue.h"

#include "xrCore/Threading/TaskManager.hpp"

#include <algorithm>
#include <functional>
#include <numeric>

namespace xray::frame
{
namespace
{
thread_local std::optional<u32> current_group;
thread_local bool runs_alone{};
}

std::optional<u32> WorkQueue::CurrentGroup() { return current_group; }

void WorkQueue::add(const Work& work)
{
    std::lock_guard lock(m_lock);
    m_waiting.push_back(work);
}

void WorkQueue::cancel(const Work& work)
{
    std::lock_guard lock(m_lock);
    std::erase_if(m_waiting, [&](const Work& other) { return other.same(work); });
}

bool WorkQueue::holds(const Work& work) const
{
    std::lock_guard lock(m_lock);
    return std::any_of(m_waiting.begin(), m_waiting.end(), [&](const Work& other) { return other.same(work); });
}

void WorkQueue::ForEachPart(
    const size_t count, const void* const context, void (*const run)(const void* context, size_t index))
{
    if (count < 2 || runs_alone)
    {
        for (size_t index = 0; index < count; ++index)
            run(context, index);
    }
    else
        TaskScheduler->ForEachIndex(count, [=](const size_t index) { run(context, index); });
}

void WorkQueue::run(const bool alone)
{
    const bool outer = std::exchange(runs_alone, alone);
    {
        std::lock_guard lock(m_lock);
        m_running.swap(m_waiting);
    }
    if (m_order == Order::ByKey)
        run_groups();
    else
    {
        for (const Work& work : m_running)
            work.run(work.object);
    }
    m_running.clear();
    runs_alone = outer;
}

void WorkQueue::run_groups()
{
    m_places.resize(m_running.size());
    std::iota(m_places.begin(), m_places.end(), 0u);
    std::sort(m_places.begin(), m_places.end(), [this](const u32 a, const u32 b)
    {
        const void* const key_a = m_running[a].key;
        const void* const key_b = m_running[b].key;
        return key_a != key_b ? std::less<>()(key_a, key_b) : a < b;
    });

    m_groups.clear();
    for (u32 i = 0; i < m_places.size(); ++i)
    {
        if (!i || m_running[m_places[i]].key != m_running[m_places[i - 1]].key)
            m_groups.push_back({i, i});
        ++m_groups.back().last;
    }
    // the first asked for starts first, wherever the keys lie in memory
    std::sort(m_groups.begin(), m_groups.end(),
        [this](const Group& a, const Group& b) { return m_places[a.first] < m_places[b.first]; });

    ForEachPart(m_groups.size(), [this](const size_t index)
    {
        // a thread that waits inside of a group may be given another one meanwhile
        const auto outer = std::exchange(current_group, u32(index));
        for (u32 i = m_groups[index].first; i < m_groups[index].last; ++i)
        {
            const Work& work = m_running[m_places[i]];
            const Prof::Zone zone(*work.type);
            work.run(work.object);
        }
        current_group = outer;
    });
}
} // namespace xray::frame
