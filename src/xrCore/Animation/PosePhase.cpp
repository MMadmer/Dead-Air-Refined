// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "PosePhase.h"

#include "Threading/ParallelFor.hpp"
#include "Threading/ScopeLock.hpp"

#include <algorithm>

namespace poses
{
void Phase::ask(Posed& skeleton)
{
    if (skeleton.m_asked.load(std::memory_order_relaxed) || skeleton.m_asked.exchange(true))
        return;
    ScopeLock lock(&m_lock);
    m_asked.push_back(&skeleton);
}

void Phase::settle_later(Posed& skeleton)
{
    if (skeleton.m_unsettled.exchange(true))
        return;
    ScopeLock lock(&m_lock);
    m_unsettled.push_back(&skeleton);
}

void Phase::forget(Posed& skeleton)
{
    ScopeLock lock(&m_lock);
    for (List* list : {&m_asked, &m_unsettled, &m_making, &m_settling})
        std::replace(list->begin(), list->end(), &skeleton, static_cast<Posed*>(nullptr));
    skeleton.m_asked = false;
    skeleton.m_unsettled = false;
}

void Phase::publish()
{
    VERIFY(!reading());
    m_making.swap(m_asked);
    for (size_t i = 0; i < m_making.size(); ++i)
        if (Posed* skeleton = m_making[i])
        {
            skeleton->m_asked = false;
            skeleton->pose_advance();
        }

    m_turn.fetch_add(1, std::memory_order_acq_rel);

    xr_parallel_for(TaskRange<size_t>(0, m_making.size(), 1), [this](const TaskRange<size_t>& part) {
        const Prof::Zone zone("poses: bones");
        for (size_t i = part.begin(); i != part.end(); ++i)
            if (m_making[i])
                m_making[i]->pose_make();
    });
    for (Posed* skeleton : m_making)
        if (skeleton)
            skeleton->pose_bound();
    m_making.clear();
}

void Phase::release()
{
    VERIFY(reading());
    m_turn.fetch_add(1, std::memory_order_acq_rel);
    m_settling.swap(m_unsettled);
    for (size_t i = 0; i < m_settling.size(); ++i)
        if (Posed* skeleton = m_settling[i])
        {
            skeleton->m_unsettled = false;
            skeleton->pose_settle();
        }
    m_settling.clear();
}

Phase& phase()
{
    static Phase instance;
    return instance;
}
} // namespace poses
