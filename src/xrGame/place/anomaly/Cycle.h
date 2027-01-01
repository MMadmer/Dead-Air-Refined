// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The life of an anomaly without the anomaly: phases that follow one another, moments within them, and the steps in which
// a body inside is treated. Time comes in whole milliseconds. What a phase ran over is the next one's, so the cycle is as
// long at any frame rate, and no moment of it is missed by a long frame.
#pragma once

#include "place/anomaly/Rules.h"
#include "xrCore/xr_types.h"

#include <algorithm>
#include <array>
#include <utility>

namespace anomaly
{
// In this order they are saved and told of.
enum class Phase : u8
{
    Idle, // nobody woke it
    Awaking,
    Blowout,
    Accumulate, // gathers its strength after a blowout
    Disabled,
    Count
};

using Phases = u8; // a bit for each

constexpr Phases only(Phase phase) { return Phases(1u << u8(phase)); }
constexpr Phases while_enabled = only(Phase::Idle) | only(Phase::Awaking) | only(Phase::Blowout) | only(Phase::Accumulate);

constexpr u32 endless = u32(-1);

// How long each phase lasts, ms.
using Lengths = std::array<u32, size_t(Phase::Count)>;

// `stirred`: somebody the anomaly answers is still inside.
constexpr Phase next_phase(Phase phase, bool stirred)
{
    switch (phase)
    {
    case Phase::Awaking: return Phase::Blowout;
    case Phase::Blowout: return Phase::Accumulate;
    case Phase::Accumulate: return stirred ? Phase::Blowout : Phase::Idle;
    default: return phase;
    }
}

// The part of a phase one update covers: its moments from `from` up to `till`, which is not among them.
struct Slice
{
    Phase phase{};
    u32 from{};
    u32 till{};
    bool last{}; // the phase is over with it

    constexpr bool has(u32 moment) const { return from <= moment && moment < till; }
    // An empty one is the moment it stands at.
    constexpr bool meets(u32 begin, u32 end) const 
    {
        return begin < end && from < end && (begin < till || begin <= from);
    }
};

// The next phase is entered by who runs the clock, and not always at once: till then the time of a phase that is over
// stands, and what passes is the next one's.
class Clock
{
public:
    Phase phase() const { return m_phase; }
    u32 time() const { return m_time; }
    Slice here() const { return { m_phase, m_time, m_time }; }

    void enter(Phase phase, const Lengths& lengths)
    {
        m_phase = phase;
        m_time = 0;
        m_ended = false;
        m_over = std::min(m_over, lengths[size_t(phase)]);
    }

    // It has been in an endless phase for so long that no moment of it is still to come.
    void rest_in(Phase phase)
    {
        m_phase = phase;
        m_time = endless / 2;
        m_ended = false;
        m_over = 0;
    }

    Slice run(u32 dt, const Lengths& lengths)
    {
        if (m_ended)
        {
            m_over += dt;
            return here();
        }

        const u32 length = lengths[size_t(m_phase)];
        Slice slice{ m_phase, m_time, m_time + std::exchange(m_over, 0) + dt };
        if (slice.till >= length)
        {
            m_over = slice.till - length;
            slice.till = length;
            slice.last = m_ended = true;
        }
        m_time = slice.till;
        return slice;
    }

private:
    Phase m_phase{};
    u32 m_time{};
    u32 m_over{}; // since the phase was over
    bool m_ended{};
};

// The numbers of the sections are for a sixtieth of a second: a body is hit once in it, and a pull is made of its shares.
class Steps
{
public:
    static constexpr float length = 1000.f / 60.f; // ms

    void run(u32 dt)
    {
        m_left += float(dt);
        const u32 made = u32(m_left / length), most = g_rules->most_steps;
        m_left -= float(made) * length;
        m_whole = std::min(made, most);
        m_share = std::min(float(dt) / length, float(most));
    }

    // Ended in this update.
    u32 whole() const { return m_whole; }
    // This update in steps.
    float share() const { return m_share; }

private:
    float m_left{};
    float m_share{};
    u32 m_whole{};
};

// What is given by the time, in equal portions: how many are due at `now`. An anomaly that gave none for long owes no more
// than `most`.
inline u32 portions_due(u32& given, u32 now, u32 period, u32 most)
{
    const u32 passed = now - given;
    given = now - passed % period;
    return std::min(passed / period, most);
}

// The share of its strength an anomaly has at a distance from its middle.
inline float strength_at(float distance, float reach, float attenuation)
{
    if (!(distance < reach))
        return 0.f;
    const float share = distance / reach;
    return std::max(1.f - attenuation * share * share, 0.f);
}
} // namespace anomaly
