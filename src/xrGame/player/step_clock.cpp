// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "player/step_clock.h"

#include <algorithm>

namespace
{
// Cycles between two steps of one foot that cannot be less.
constexpr float soonest = 0.35f;
// A foot that comes down in the new clip a little before the moment it begins at has not come down in the old one when it
// was not heard for about a cycle.
constexpr float just_missed = 0.25f, missed_from = 0.6f, missed_to = 1.5f;
// Seconds of a clip more than its rate explains: somebody has set its time.
constexpr float leap = 0.1f;
} // namespace

void StepClock::clear()
{
    m_moments.clear();
    m_turn = m_cycle = m_told = 0.f;
    m_down_at = {};
    m_due = {};
}

std::optional<float> StepClock::cycles_since(const u32 leg, const float rate, const u32 time) const
{
    if (!m_down_at[leg] || m_cycle <= 0.f)
        return {};
    return float(time - *m_down_at[leg]) * 0.001f * rate / m_cycle;
}

void StepClock::make_due(const Moment& moment, const float rate, const u32 time)
{
    if (moment.leg >= most_legs || m_due[moment.leg])
        return;
    if (const std::optional<float> since = cycles_since(moment.leg, rate, time); since && *since < soonest)
        return;
    m_due[moment.leg] = Due{moment.power, time};
}

void StepClock::begin(const std::span<const Moment> moments, const float turn, const float cycle, const float at,
    const float rate, const u32 time)
{
    m_moments.assign(moments.begin(), moments.end());
    m_turn = turn;
    m_cycle = cycle;
    m_told = at;
    m_passed_at = time;

    for (const Moment& moment : m_moments)
    {
        if (moment.leg >= most_legs)
            continue;
        float back = at - moment.seconds;
        if (back < 0.f)
            back += m_turn;
        if (back < 0.f || back >= just_missed * m_cycle)
            continue;
        const std::optional<float> since = cycles_since(moment.leg, rate, time);
        if (since && *since > missed_from && *since < missed_to)
            make_due(moment, rate, time);
    }
}

void StepClock::pass(const float at, const float rate, const u32 time)
{
    const float seconds = float(time - m_passed_at) * 0.001f, from = m_told;
    m_passed_at = time;
    m_told = at;
    if (rate <= 0.f)
        return;

    const bool turned = at < from && m_turn > 0.f && from - at > 0.5f * m_turn;
    const float gone = turned ? at - from + m_turn : at - from;
    if (gone <= 0.f || gone > 1.5f * seconds * rate + leap)
        return;

    for (const Moment& moment : m_moments)
    {
        const bool passed = turned ? moment.seconds >= from || moment.seconds < at :
                                     moment.seconds >= from && moment.seconds < at;
        if (passed)
            make_due(moment, rate, time);
    }
}
