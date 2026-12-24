// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "space_restriction.h"

#include "space_restriction_manager.h"

#include "xrCore/Prof.h"
#include "xrCore/Threading/TaskManager.hpp"

#include <utility>

CSpaceRestriction::CSpaceRestriction(const CSpaceRestrictionManager& manager, const shared_str& out, const shared_str& in)
    : m_manager(manager), m_out_restrictions(out), m_in_restrictions(in)
{
    _SequenceToList(m_out, out.c_str());
    _SequenceToList(m_in, in.c_str());
    meet();
}

bool CSpaceRestriction::find(const xr_vector<shared_str>& names, xr_vector<const IRestrictor*>& restrictors) const
{
    for (const shared_str& name : names)
    {
        const IRestrictor* restrictor = m_manager.restrictor(name);
        if (!restrictor)
            return false;
        restrictors.push_back(restrictor);
    }
    return true;
}

void CSpaceRestriction::meet()
{
    m_all_there = find(m_out, m_out_there) && find(m_in, m_in_there);
}

void CSpaceRestriction::forget()
{
    if (const TaskHandle ahead = std::exchange(m_ahead, {}))
    {
        const Prof::Zone zone("restrictors: waited for");
        TaskScheduler->Wait(ahead);
    }
    m_snapshot.reset();
    m_is_known = false;
    m_all_there = false;
    m_out_there.clear();
    m_in_there.clear();
}

bool CSpaceRestriction::minds(const shared_str& restrictor) const
{
    const auto names = [&](const xr_vector<shared_str>& list) { return std::find(list.begin(), list.end(), restrictor) != list.end(); };
    return names(m_out) || names(m_in);
}

const CRestrictionSnapshot* CSpaceRestriction::snapshot() const
{
    if (!m_all_there)
        return nullptr;
    if (!m_is_known.load(std::memory_order_acquire))
    {
        std::lock_guard lock(m_making);
        if (!m_is_known.load(std::memory_order_relaxed))
        {
            const Prof::Zone zone("restrictors: made");
            m_snapshot = std::make_unique<const CRestrictionSnapshot>(m_out_there, m_in_there);
            m_is_known.store(true, std::memory_order_release);
        }
    }
    return m_snapshot.get();
}

void CSpaceRestriction::make_ahead()
{
    if (m_all_there && !m_ahead && !m_is_known)
        m_ahead = TaskScheduler->AddJob(JobPriority::High, "ai: restrictors", [this] { snapshot(); });
}

bool CSpaceRestriction::is_being_made() const { return !TaskScheduler->IsFinished(m_ahead); }
