// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "player/step_clock.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace
{
// configs\engine\footsteps.ltx
struct FootstepTimesData
{
    float soonest, just_missed;
    Fvector2 missed_after;
    float faster_by, leap;
    u32 too_late;

    void Read(const Tuning::Section& in)
    {
        in(soonest, "soonest");
        in(just_missed, "just_missed");
        in(missed_after, "missed_after");
        in(faster_by, "faster_by");
        in(leap, "leap");
        in(too_late, "too_late");
    }
};
const Tuning::Table<FootstepTimesData> g_footstep_times{"engine_footstep_times"};
} // namespace

u32 StepClock::too_late() { return g_footstep_times->too_late; }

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
    if (const std::optional<float> since = cycles_since(moment.leg, rate, time); since && *since < g_footstep_times->soonest)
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
        if (back < 0.f || back >= g_footstep_times->just_missed * m_cycle)
            continue;
        const std::optional<float> since = cycles_since(moment.leg, rate, time);
        if (since && *since > g_footstep_times->missed_after.x && *since < g_footstep_times->missed_after.y)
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
    if (gone <= 0.f || gone > g_footstep_times->faster_by * seconds * rate + g_footstep_times->leap)
        return;

    for (const Moment& moment : m_moments)
    {
        const bool passed = turned ? moment.seconds >= from || moment.seconds < at :
                                     moment.seconds >= from && moment.seconds < at;
        if (passed)
            make_due(moment, rate, time);
    }
}
