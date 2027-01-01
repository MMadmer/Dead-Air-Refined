// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <algorithm>

#include "xrCommon/xr_unordered_map.h"
#include "xrCore/Tuning.h"
#include "xrCore/clsid.h"

// configs\engine\offline_pace.ltx.
struct OfflinePace
{
    u32 stretch_most;
    float cost_passes;

    void Read(const Tuning::Section& in)
    {
        in(stretch_most, "stretch_most", 1);
        in(cost_passes, "cost_passes", 1.f);
    }
};
inline const Tuning::Table<OfflinePace> g_offline_pace{"engine_offline_pace"};

// How many offline objects are due. The offline world runs by the clock: as many objects a sixtieth of a second as the
// configs say, whatever the frame rate is. What a pass had no time for is owed to the next ones, up to one round of all
// the objects.
class CALifePace
{
    static constexpr u64 updates_a_second = 60;
    static constexpr u64 whole = 1000; // an object, in the units of m_due

    u64 m_due{};
    u32 m_time{};
    bool m_started{};

public:
    // The clock is in milliseconds.
    u32 due(u32 now, u32 objects_per_update, u32 round)
    {
        if (!m_started)
            m_due = objects_per_update * whole;
        else if (now > m_time)
            m_due += (now - m_time) * updates_a_second * objects_per_update;
        m_started = true;
        m_time = now;
        m_due = std::min(m_due, round * whole);
        return u32(m_due / whole);
    }

    void done(u32 count) { m_due -= std::min(m_due, count * whole); }

    // How many times its time a pass may take: as many as what is due exceeds the share of a sixtieth of a second. Where
    // a share costs more than a pass has, the pace holds all the same; where it costs very much more, the frame does.
    static u32 stretch(u32 due, u32 objects_per_update)
    {
        return std::clamp(due / std::max(objects_per_update, 1u), 1u, g_offline_pace->stretch_most);
    }
};

// What an update of an object of a class takes, in seconds. A pass ends before the object there is no time left for, and
// so a costly update is the last one of its pass or the first and only one of the next.
class CALifeCosts
{
    xr_unordered_map<CLASS_ID, float> m_costs;

public:
    bool fits(CLASS_ID class_id, float elapsed, float limit) const
    {
        const auto cost = m_costs.find(class_id);
        return elapsed + (cost == m_costs.end() ? 0.f : cost->second) < limit;
    }

    void took(CLASS_ID class_id, float seconds)
    {
        if (const auto [cost, first] = m_costs.try_emplace(class_id, seconds); !first)
            cost->second += (seconds - cost->second) / g_offline_pace->cost_passes;
    }
};
