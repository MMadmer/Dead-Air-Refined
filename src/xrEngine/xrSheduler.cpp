// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrSheduler.h"

#include "GameFont.h"
#include "ISheduled.h"
#include "PerformanceAlert.hpp"
#include "xrCore/Prof.h"
#include "xrCore/Threading/ScopeLock.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <utility>

namespace
{
constexpr u64 frame_step = 100'000; // ns, of CSheduler::m_frames

// Gives a held lock away for the time of a scope.
class ScopeOpenLock : Noncopyable
{
    Lock& m_lock;

public:
    explicit ScopeOpenLock(Lock& lock) : m_lock(lock) { m_lock.Leave(); }
    ~ScopeOpenLock() { m_lock.Enter(); }
};

// The nanoseconds since the time, which becomes now.
u32 take_lap(u64& time, const u64 now) { return u32(_min(now - std::exchange(time, now), u64(u32(-1)))); }

float to_ms(const u64 ns) { return float(double(ns) / 1'000'000.); }
} // namespace

u64 CSheduler::SteadyClock()
{
    return u64(std::chrono::nanoseconds(std::chrono::steady_clock::now().time_since_epoch()).count());
}

//-------------------------------------------------------------------------------------
void CSheduler::Register(ISheduled* object, const bool realtime)
{
    ScopeLock lock{&m_lock};
    VERIFY(!Registered(object));
    Unregister(object);

    u32 slot;
    if (m_free.empty())
    {
        slot = u32(m_entries.size());
        m_entries.emplace_back();
        m_due.push_back(never);
    }
    else
    {
        slot = m_free.back();
        m_free.pop_back();
    }

    m_entries[slot] = {.object = object, .sequence = ++m_sequence, .realtime = realtime};
    object->GetSchedulerData().slot = slot;
    m_joining.push_back({slot, m_sequence});
}

void CSheduler::Unregister(ISheduled* object)
{
    ScopeLock lock{&m_lock};
    if (Registered(object))
        Release(object->GetSchedulerData().slot);
}

bool CSheduler::Registered(ISheduled* object) const
{
    ScopeLock lock{&m_lock};
    const u32 slot = object->GetSchedulerData().slot;
    return slot < m_entries.size() && m_entries[slot].object == object;
}

CSheduler::Entry* CSheduler::Find(const Ticket& ticket)
{
    Entry& entry = m_entries[ticket.slot];
    return entry.object && entry.sequence == ticket.sequence ? &entry : nullptr;
}

// The tickets of the entry stay where they are: nothing is found by them any more.
void CSheduler::Release(const u32 slot)
{
    Entry& entry = m_entries[slot];
    if (m_turn.load(std::memory_order_relaxed) == entry.sequence)
        m_turn.store(0, std::memory_order_relaxed);
    if (entry.kind != no_kind)
        --m_kinds[entry.kind].objects;
    m_demand -= entry.load;

    entry = {};
    m_due[slot] = never;
    m_free.push_back(slot);
}

void CSheduler::Destroy()
{
    ScopeLock lock{&m_lock};
#ifdef DEBUG
    for (const Entry& entry : m_entries)
        if (entry.object)
            Msg("! Still in the scheduler at the end: %s", typeid(*entry.object).name());
#endif
    m_entries.clear();
    m_due.clear();
    m_free.clear();
    m_joining.clear();
    m_realtime.clear();
    m_kinds.clear();
    m_demand = 0;
}

//-------------------------------------------------------------------------------------
u32 CSheduler::KindOf(const ISheduled& object)
{
    const std::type_info* const type = &typeid(object);
    const auto it = std::ranges::find(m_kinds, type, &Kind::type);
    if (it != m_kinds.end())
        return u32(it - m_kinds.begin());
    m_kinds.push_back({.type = type});
    return u32(m_kinds.size() - 1);
}

void CSheduler::SetCost(Entry& entry, const u32 cost)
{
    entry.cost = cost;
    m_demand -= entry.load;
    entry.load = u32(_min(u64(cost) * 1000 / entry.period, u64(u32(-1))));
    m_demand += entry.load;
}

void CSheduler::Admit(const u32 now)
{
    for (const Ticket& ticket : m_joining)
    {
        Entry* const entry = Find(ticket);
        if (!entry)
            continue;

        entry->last = now;
        entry->kind = KindOf(*entry->object);
        Kind& kind = m_kinds[entry->kind];
        ++kind.objects;
        if (entry->realtime)
        {
            m_realtime.push_back(ticket);
            continue;
        }

        entry->fresh = true;
        entry->period = entry->object->GetSchedulerData().Period(0.f);
        SetCost(*entry, kind.cost);
        m_due[ticket.slot] = now;
    }
    m_joining.clear();
}

void CSheduler::Note(const u32 index, const u32 spent, const u32 late)
{
    Kind& kind = m_kinds[index];
    kind.cost = kind.cost ? u32((u64(kind.cost) * 15 + spent) / 16) : spent;
    ++kind.turns;
    kind.spent += spent;
    kind.late += late;
    kind.longest = _max(kind.longest, spent);
    kind.latest = _max(kind.latest, late);
}

//-------------------------------------------------------------------------------------
void CSheduler::RunRealtime(const u32 now)
{
    u64 time = m_clock();
    for (size_t i = 0; i < m_realtime.size(); ++i)
    {
        Entry* const entry = Find(m_realtime[i]);
        if (!entry)
            continue;

        ISheduled* const object = entry->object;
        const u32 kind = entry->kind;
        const u32 elapsed = now - std::exchange(entry->last, now);
        {
            ScopeOpenLock open{m_lock};
            if (!object->shedule_Needed())
                continue;
            const Prof::Zone zone(*m_kinds[kind].type);
            object->shedule_Update(elapsed);
        }
        Note(kind, take_lap(time, m_clock()), 0);
    }
    std::erase_if(m_realtime, [this](const Ticket& ticket) { return !Find(ticket); });
}

// What the entries ask for in the time since the last update, and a quarter more.
void CSheduler::SetAllowance(const u32 now, const bool unlimited)
{
    const u64 passed = _min(now - std::exchange(m_updated, now), 1000u);
    m_allowance = unlimited ? u64(-1) : std::clamp(m_demand * passed / 1000 * 5 / 4, shortest_allowance, longest_allowance);
}

// What is due, the most late for its period first and in the order of registration where that is the same. A turn that
// alone is more than the allowance fits nowhere but at the beginning: the first of these goes there.
void CSheduler::Choose(const u32 now)
{
    // Few of the many looked through are due, and a branch could not guess them: every slot is written, a due one stays.
    m_slots.resize(m_due.size());
    size_t count = 0;
    for (u32 slot = 0; slot < u32(m_due.size()); ++slot)
    {
        m_slots[count] = slot;
        count += m_due[slot] < now;
    }

    m_candidates.clear();
    for (size_t i = 0; i < count; ++i)
    {
        const u32 slot = m_slots[i];
        const Entry& entry = m_entries[slot];
        const float late = float(now - m_due[slot]) / float(entry.period);
        // the bits of positive numbers are in the order of the numbers
        const u32 early = u32(-1) - std::bit_cast<u32>(late);
        m_candidates.push_back({u64(early) << 32 | entry.sequence, slot, late});
    }
    std::ranges::sort(m_candidates, {}, &Candidate::order);

    const auto heavy = std::ranges::find_if(m_candidates, [this](const Candidate& it) { return m_entries[it.slot].cost > m_allowance; });
    if (heavy != m_candidates.end())
        std::rotate(m_candidates.begin(), heavy, heavy + 1);
}

void CSheduler::RunDue(const u32 now)
{
    Choose(now);

    const u64 start = m_clock();
    u64 time = start;
    bool first = true;
    for (const Candidate& candidate : m_candidates)
    {
        const u32 slot = candidate.slot;
        const u32 sequence = u32(candidate.order);
        Entry* entry = Find({slot, sequence});
        if (!entry)
            continue; // it left in the turn of another

        // Whoever is late by a whole period does not wait for a calm frame any more.
        const u64 limit = candidate.late > 1.f ? _max(m_allowance, longest_allowance) : m_allowance;
        if (!first && time - start + entry->cost > limit)
        {
            ++m_put_off;
            continue;
        }

        ISheduled* const object = entry->object;
        const u32 kind = entry->kind;
        const u32 late = now - m_due[slot];
        const u32 elapsed = now - entry->last;
        u32 period = 0;
        m_turn.store(sequence, std::memory_order_relaxed);
        {
            ScopeOpenLock open{m_lock};
            if (object->shedule_Needed())
            {
                SchedulerData& data = object->GetSchedulerData();
                const Prof::Zone zone(*m_kinds[kind].type);
                object->shedule_Update(clampr(elapsed, 1u, _max(data.t_max, 1000u)));
                if (m_turn.load(std::memory_order_relaxed))
                    period = data.Period(object->shedule_Scale());
            }
        }

        const bool left = !m_turn.load(std::memory_order_relaxed);
        const u32 spent = take_lap(time, m_clock());
        if (!left && !period)
        {
            Release(slot);
            continue;
        }

        first = false;
        Note(kind, spent, late);
        if (left)
            continue;

        entry = &m_entries[slot];
        entry->last = now;
        entry->period = period;
        SetCost(*entry, entry->cost ? u32((u64(entry->cost) * 7 + spent) / 8) : spent);

        // What was registered together takes its first turns together. The second ones are spread evenly over the period.
        constexpr u32 golden = 2654435769u; // of the whole numbers below 2^32
        const u32 wait = entry->fresh ? 1 + u32(u64(period) * (sequence * golden) >> 32) : period;
        entry->fresh = false;
        m_due[slot] = now + wait;
    }
    m_turn.store(0, std::memory_order_relaxed);
}

void CSheduler::Update(const u32 now, const bool unlimited)
{
    m_stats.Update.Begin();
    const u64 start = m_clock();
    {
        ScopeLock lock{&m_lock};
        Admit(now);
        SetAllowance(now, unlimited);
        RunRealtime(now);
        RunDue(now);
        Admit(now);
        ++m_frames[_min(size_t((m_clock() - start) / frame_step), frame_steps - 1)];
    }
    m_stats.Update.End();
}

//-------------------------------------------------------------------------------------
void CSheduler::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    m_stats.FrameEnd();
    const float percentage = 100.f * m_stats.Update.result / Device.GetStats().EngineTotal.result;
    font.OutNext("Object Scheduler:");
    font.OutNext("- update:     %2.2fms, %2.1f%%", m_stats.Update.result, percentage);
    font.OutNext("- allowance:  %2.2fms", to_ms(_min(m_allowance, longest_allowance)));
    if (alert && m_stats.Update.result > 3.0f)
        alert->Print(font, "Update    > 3ms:  %3.1f", m_stats.Update.result);
    m_stats.FrameStart();
}

void CSheduler::Report()
{
    ScopeLock lock{&m_lock};

    u32 frames = 0;
    for (const u32 count : m_frames)
        frames += count;
    // the end of the step below which the share of the updates lies
    const auto below = [&](const float share)
    {
        u32 rest = u32(float(frames) * share) + 1;
        size_t step = 0;
        while (step < frame_steps - 1 && m_frames[step] < rest)
            rest -= m_frames[step++];
        return to_ms((step + 1) * frame_step);
    };

    Msg("- %zu objects ask for %.1f ms a second", m_entries.size() - m_free.size(), to_ms(m_demand));
    Msg("- %u updates: half of them within %.1f ms, 99 of 100 within %.1f ms, 999 of 1000 within %.1f ms; %u turns put off",
        frames, below(.5f), below(.99f), below(.999f), m_put_off);

    xr_vector<const Kind*> kinds;
    for (const Kind& kind : m_kinds)
        if (kind.objects || kind.turns)
            kinds.push_back(&kind);
    std::ranges::sort(kinds, std::ranges::greater{}, &Kind::spent);

    Msg("- %-32s %7s %8s %9s %8s %8s %8s %9s", "class", "objects", "turns", "total ms", "mean us", "max us", "late ms", "latest ms");
    for (const Kind* const kind : kinds)
    {
        const u32 turns = _max(kind->turns, 1u);
        Msg("- %-32s %7u %8u %9.1f %8.1f %8.1f %8.1f %9u", Prof::name_of(*kind->type), kind->objects, kind->turns, to_ms(kind->spent),
            to_ms(kind->spent / turns) * 1000.f, to_ms(kind->longest) * 1000.f, float(kind->late) / float(turns), kind->latest);
    }

    for (Kind& kind : m_kinds)
        kind = {.type = kind.type, .objects = kind.objects, .cost = kind.cost};
    m_frames = {};
    m_put_off = 0;
}
