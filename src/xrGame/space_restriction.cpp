// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "space_restriction.h"

#include "space_restriction_manager.h"

CSpaceRestriction::CSpaceRestriction(const CSpaceRestrictionManager& manager, const shared_str& out, const shared_str& in)
    : m_manager(manager), m_out_restrictions(out), m_in_restrictions(in)
{
    _SequenceToList(m_out, out.c_str());
    _SequenceToList(m_in, in.c_str());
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

const CRestrictionSnapshot* CSpaceRestriction::snapshot() const
{
    if (!m_is_known.load(std::memory_order_acquire))
    {
        std::lock_guard lock(m_making);
        if (!m_is_known.load(std::memory_order_relaxed))
        {
            xr_vector<const IRestrictor*> out, in;
            if (find(m_out, out) && find(m_in, in))
                m_snapshot = std::make_unique<const CRestrictionSnapshot>(out, in);
            m_is_known.store(true, std::memory_order_release);
        }
    }
    return m_snapshot.get();
}

void CSpaceRestriction::on_restrictor_change(const shared_str& restrictor)
{
    const auto names = [&](const xr_vector<shared_str>& list) { return std::find(list.begin(), list.end(), restrictor) != list.end(); };
    if (!names(m_out) && !names(m_in))
        return;
    m_snapshot.reset();
    m_is_known = false;
}
