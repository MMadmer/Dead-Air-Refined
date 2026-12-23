// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <algorithm>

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
};
