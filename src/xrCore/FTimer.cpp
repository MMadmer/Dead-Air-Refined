#include "stdafx.h"
#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <ranges>

bool g_bEnableStatGather = false;

std::atomic<bool> CTimerBase::frameClockActive{false};
std::atomic<CTimerBase::Clock::rep> CTimerBase::frameClockNow{0};

void CStatTimer::FrameStart()
{
    accum = Duration();
    count = 0;
}

void CStatTimer::FrameEnd()
{
    const float time = GetElapsed_sec() * 1000.0f;
    if (time > result)
        result = time;
    else
        result = 0.99f * result + 0.01f * time;
}

pauseMngr& g_pauseMngr()
{
    static pauseMngr manager;
    return manager;
}

pauseMngr::pauseMngr() { m_timers.reserve(3); }

void pauseMngr::Say(
    const Word word, const bool clock, const bool sounds, const std::string_view who, const void* const of)
{
    const auto found =
        std::ranges::find_if(m_claims, [&](const Claim& known) { return known.of == of && known.who == who; });
    Claim claim{ who, of, Word::None, Word::None, 0 };
    if (found != m_claims.end())
        claim = *found;

    if (clock)
        claim.clock = word;
    if (sounds && claim.sounds != word)
    {
        claim.sounds = word;
        claim.since = ++m_holds;
    }

    const bool says = claim.clock != Word::None || claim.sounds != Word::None;
    if (found != m_claims.end() && says && word == Word::None)
        *found = claim;
    else
    {
        if (found != m_claims.end())
            m_claims.erase(found);
        if (says)
            m_claims.push_back(claim);
    }
    Settle();
}

void pauseMngr::Resume()
{
    std::erase_if(m_claims, [](const Claim& claim) { return claim.clock == Word::Stop; });
    Settle();
}

void pauseMngr::Settle()
{
    u32 held_before = 0;
    for (const Claim& claim : m_claims | std::views::reverse)
    {
        if (claim.sounds == Word::Run)
            break;
        if (claim.sounds == Word::Stop)
            held_before = std::max(held_before, claim.since);
    }
    // Sounds that nobody has held until now are taken as they are, those of the time between as well.
    if (held_before && !HoldsSounds())
    {
        held_before = ++m_holds;
        for (Claim& claim : m_claims)
            if (claim.sounds == Word::Stop)
                claim.since = held_before;
    }
    m_held_before = held_before;

    Word clock = Word::None;
    bool world_held = false;
    for (const Claim& claim : m_claims)
    {
        if (claim.clock != Word::None)
            clock = claim.clock;
        if (claim.sounds == Word::Stop)
            world_held = true;
        else if (claim.clock == Word::Run || claim.sounds == Word::Run)
            world_held = false;
    }
    m_world_held = world_held;

    if (const bool stands = clock == Word::Stop; stands != Paused())
        for (CTimer_paused* timer : m_timers)
            timer->Pause(stands);
    m_clock = clock;
}

void pauseMngr::Register(CTimer_paused& t) { m_timers.push_back(&t); }

void pauseMngr::UnRegister(CTimer_paused& t)
{
    const auto it = std::find(m_timers.cbegin(), m_timers.cend(), &t);
    if (it != m_timers.end())
        m_timers.erase(it);
}
