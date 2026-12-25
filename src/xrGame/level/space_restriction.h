// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Restrictors that are minded together: their names, those of them that are on the level and what they come to.
#pragma once

#include "level/space_restriction_snapshot.h"

#include "xrCore/Threading/Task.hpp"

#include <atomic>
#include <memory>

class CSpaceRestrictionManager;

class CSpaceRestriction
{
public:
    // Those that may not be left and those that may not be entered.
    CSpaceRestriction(const CSpaceRestrictionManager& manager, xr_vector<shared_str> out, xr_vector<shared_str> in);
    CSpaceRestriction(const CSpaceRestriction&) = delete;
    ~CSpaceRestriction() { forget(); }

    // As lists, in the order of the names.
    const shared_str& out_restrictions() const { return m_out_restrictions; }
    const shared_str& in_restrictions() const { return m_in_restrictions; }

    // What they come to, on any thread; who asks before it is made makes it or waits for whoever does. Nothing while one of
    // them is not on the level: until then the others hold nobody either.
    const CRestrictionSnapshot* snapshot() const;
    // Has it made in the background, for those who will ask. The game thread's.
    void make_ahead();
    bool is_being_made() const;
    bool minds(const shared_str& restrictor) const;
    // Before one of its restrictors goes from the level or another comes in its place, and after that. The game thread's,
    // while no worker asks.
    void forget();
    void meet();

private:
    const CSpaceRestrictionManager& m_manager;
    xr_vector<shared_str> m_out;
    xr_vector<shared_str> m_in;
    const shared_str m_out_restrictions;
    const shared_str m_in_restrictions;

    bool m_all_there{};
    xr_vector<const IRestrictor*> m_out_there;
    xr_vector<const IRestrictor*> m_in_there;
    TaskHandle m_ahead;

    mutable std::mutex m_making;
    mutable std::atomic<bool> m_is_known{};
    mutable std::unique_ptr<const CRestrictionSnapshot> m_snapshot;

    bool find(const xr_vector<shared_str>& names, xr_vector<const IRestrictor*>& restrictors) const;
};
