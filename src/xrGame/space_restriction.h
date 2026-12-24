// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Restrictors that are minded together, by their names.
#pragma once

#include "space_restriction_snapshot.h"

#include <atomic>
#include <memory>

class CSpaceRestrictionManager;

class CSpaceRestriction
{
public:
    // The lists of those that may not be left and of those that may not be entered.
    CSpaceRestriction(const CSpaceRestrictionManager& manager, const shared_str& out, const shared_str& in);
    CSpaceRestriction(const CSpaceRestriction&) = delete;

    const shared_str& out_restrictions() const { return m_out_restrictions; }
    const shared_str& in_restrictions() const { return m_in_restrictions; }

    // What they come to, found by the first who asks, on any thread. Nothing while one of them is not on the level: until
    // then the others hold nobody either.
    const CRestrictionSnapshot* snapshot() const;
    // One of the level's restrictors has come or gone. The game thread's, while no worker asks.
    void on_restrictor_change(const shared_str& restrictor);

private:
    const CSpaceRestrictionManager& m_manager;
    const shared_str m_out_restrictions;
    const shared_str m_in_restrictions;
    xr_vector<shared_str> m_out;
    xr_vector<shared_str> m_in;

    mutable std::mutex m_making;
    mutable std::atomic<bool> m_is_known{};
    mutable std::unique_ptr<const CRestrictionSnapshot> m_snapshot;

    bool find(const xr_vector<shared_str>& names, xr_vector<const IRestrictor*>& restrictors) const;
};
