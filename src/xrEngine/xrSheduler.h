// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Thinking in turns. An object takes a turn once in a period of its own (SchedulerData::Period), a real-time object once
// a frame and before all others. A frame gives the turns the time they need on the average and a quarter more: what falls
// due together is spread over the next frames instead of making one of them long, the most late for its period first.
// When more is asked for than a frame may ever give, the periods grow, all of them alike.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/FTimer.h"
#include "xrCore/Threading/Lock.hpp"

#include <array>
#include <atomic>
#include <typeinfo>

class ISheduled;

class CSheduler
{
public:
    using Clock = u64 (*)(); // nanoseconds

    // What the turns of a frame may take, in nanoseconds: no less than the first, and no more than the second and the turn
    // that began before it was over.
    static constexpr u64 shortest_allowance = 1'500'000;
    static constexpr u64 longest_allowance = 10'000'000;

    explicit CSheduler(Clock clock = &SteadyClock) : m_clock(clock) {}

    // Any thread. A real-time object takes its first turn in the next update; another one is found by it, and takes its
    // first turn in the one after.
    void Register(ISheduled* object, bool realtime = false);
    // Any thread, for an object that is not there too. No turn begins once it returns.
    void Unregister(ISheduled* object);
    [[nodiscard]] bool Registered(ISheduled* object) const;

    // Gives the turns that are due before now, in milliseconds of the game; without a limit all of them.
    void Update(u32 now, bool unlimited);
    void Destroy();

    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);
    // Prints every class of objects with what its turns took and how late they came since the last report.
    void Report();

private:
    static constexpr u32 never = u32(-1);
    static constexpr u32 no_kind = u32(-1);
    static constexpr size_t frame_steps = 200; // of a tenth of a millisecond

    struct Entry
    {
        ISheduled* object{};
        u32 sequence{}; // the number of its registration, which tells it from what had the slot before
        u32 last{}; // the time of its last turn
        u32 period{};
        u32 cost{}; // of a turn, ns
        u32 load{}; // ns of turns a second of the game asks for
        u32 kind{no_kind};
        bool realtime{};
        bool fresh{}; // has not taken a turn yet
    };

    struct Ticket
    {
        u32 slot, sequence;
    };

    struct Candidate
    {
        u64 order; // the smallest goes first
        u32 slot;
        float late; // in its periods
    };

    // What is known of the objects of one class.
    struct Kind
    {
        const std::type_info* type{};
        u32 objects{};
        u32 cost{}; // of a turn, ns: what is expected of a new object
        // since the last report
        u32 turns{};
        u32 longest{}; // ns
        u32 latest{}; // ms
        u64 spent{}; // ns
        u64 late{}; // ms, of all turns
    };

    struct Statistics
    {
        CStatTimer Update;

        Statistics() { FrameStart(); }
        void FrameStart() { Update.FrameStart(); }
        void FrameEnd() { Update.FrameEnd(); }
    };

    const Clock m_clock;
    mutable Lock m_lock; // of everything below, but not held while an object takes its turn

    // Slots. The times stand by themselves: every frame looks through all of them.
    xr_vector<Entry> m_entries;
    xr_vector<u32> m_due;
    xr_vector<u32> m_free;
    u32 m_sequence{};

    xr_vector<Ticket> m_joining; // registered since the last update
    xr_vector<Ticket> m_realtime;
    // of one update, kept for their storage
    xr_vector<u32> m_slots;
    xr_vector<Candidate> m_candidates;
    std::atomic<u32> m_turn{}; // the registration whose turn it is, 0 when it has left in the middle of it

    u64 m_demand{}; // the load of all entries
    u64 m_allowance{shortest_allowance};
    u32 m_updated{}; // the time of the last update

    xr_vector<Kind> m_kinds;
    Statistics m_stats;
    std::array<u32, frame_steps> m_frames{}; // how many updates took so many steps since the last report
    u32 m_put_off{}; // turns that waited for another frame since then

    static u64 SteadyClock();

    [[nodiscard]] Entry* Find(const Ticket& ticket);
    void Release(u32 slot);
    void Admit(u32 now);
    [[nodiscard]] u32 KindOf(const ISheduled& object);
    void SetCost(Entry& entry, u32 cost);
    void Note(u32 kind, u32 spent, u32 late);
    void SetAllowance(u32 now, bool unlimited);
    void Choose(u32 now);
    void RunRealtime(u32 now);
    void RunDue(u32 now);
};
