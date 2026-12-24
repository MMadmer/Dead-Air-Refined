// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>

// Work that is done a little at an update: so much of it a second, however often the updates come, and in none of them
// more than `most`.
class SoundPace
{
public:
    [[nodiscard]] u32 take(float seconds, float a_second, u32 most)
    {
        m_due = std::min(m_due + seconds * a_second, float(most));
        const u32 now = u32(m_due);
        m_due -= float(now);
        return now;
    }

private:
    float m_due{};
};

// What work that is done over and over takes, in milliseconds.
class SoundCost
{
public:
    float last{}, longest{}; // the longest of the last second

    void add(double seconds, double now)
    {
        last = float(seconds * 1000.);
        if (now >= m_until)
        {
            m_until = now + 1.;
            longest = 0.f;
        }
        longest = std::max(longest, last);
    }

private:
    double m_until{};
};
