// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lane the game's data comes over (docs/dead-air/ASSETS.md). A piece of work is loaded by a job of the background - its
// file read and parsed, its device objects made - and finished on the game thread, step by step, within the time a frame
// gives. What is needed sooner goes first, what nobody needs any more is dropped.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/ReadAhead.h"
#include "xrCore/Threading/Task.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace Assets
{
enum class Priority : u8
{
    Blocking, // the game stands until it comes
    Missing, // its place in the picture is empty
    Visible, // it is in the picture, something stands in for it
    Announced, // it will be needed in a moment
    Prefetch, // it may be needed; always leaves a loader for the others
    Derived, // made of what is there already, however long it takes: beside the loaders and below everything else
};

struct Order
{
    Priority priority{Priority::Announced};
    // Of one priority the greater need goes first, of the same need the older.
    float need{};
    // Whose it is, for drop_of and finish_all_of.
    const void* owner{};
    // It goes with the level.
    bool of_level{};
};

// The handle of what was asked for. It stays valid until the work is finished or dropped, and never means another one.
struct Ticket
{
    u32 place{};
    u32 generation{};

    explicit operator bool() const { return generation != 0; }
    bool operator==(const Ticket&) const = default;
};

class Work
{
public:
    // On the thread that drops it, or on the game thread once it has been loaded.
    virtual ~Work() = default;
    // Any thread: everything that needs neither the game nor its scripts.
    virtual void load() = 0;
    // The game thread: a step of what is left, true when that was the last.
    virtual bool finish() { return true; }
};

class Lane
{
public:
    // The loaders beside the frames of a game in play, and the part of the makers of what is derived; while a level loads
    // there are as many as start allows.
    static constexpr u32 IN_PLAY = 2, MAKERS_IN_PLAY = 4;

    // While one lives no loader loads, and none does when it has been made: for a change of what the loaders read. The
    // thread that has it may still load what it cannot wait for.
    class Pause
    {
    public:
        explicit Pause(Lane& lane);
        ~Pause();
        Pause(const Pause&) = delete;
        Pause& operator=(const Pause&) = delete;

    private:
        Lane& m_lane;
    };

    Lane() = default;
    ~Lane();
    Lane(const Lane&) = delete;
    Lane& operator=(const Lane&) = delete;

    // The game thread's. From here on so many pieces may be loaded at once, and so many made beside them of what is there;
    // before it they wait for finish_now or finish_all_of.
    void start(u32 loaders, u32 makers = 1);
    // The last loader is waited for, what is not finished is dropped.
    void stop();
    void all_at_work(bool all);

    // From any thread.
    Ticket add(std::unique_ptr<Work> work, const Order& order);
    // Moves it forward to the order's priority and need, never back, and makes it its owner's if it names one. False: the
    // ticket is of nothing any more.
    bool raise(Ticket ticket, const Order& order);
    [[nodiscard]] bool pending(Ticket ticket) const;
    // Has the files the work will read brought before a loader comes to it, the ones of the work that comes first before the
    // others. Nothing is looked up for work a loader has taken by then, which reads them itself. A ReadAhead::Pause comes
    // between the last wish and the end of the lane.
    void read_ahead(Ticket ticket, ReadAhead::Wish wish);
    // Work being loaded is let go of when it comes.
    void drop(Ticket ticket);
    void drop_of(const void* owner);
    void drop_level();

    // The game thread's. Loads what no loader has begun, waits for the one that has, and finishes it.
    void finish_now(Ticket ticket);
    // Without `wait` what a loader holds stays with it.
    void finish_all_of(const void* owner, bool wait = true);
    // Finishes what has come for about so many microseconds. False: more has come than that.
    bool pump(u32 microseconds);

    struct Figures
    {
        u32 queued;
        u32 loading;
        u32 loaded;
    };
    [[nodiscard]] Figures figures() const;

private:
    enum class State : u8
    {
        Free,
        Queued,
        Loading,
        Loaded,
        Finishing,
    };

    struct Slot
    {
        std::unique_ptr<Work> work;
        Order order;
        u64 turn{}; // of its request, wherever it waits
        u32 generation{};
        // Changes with every place in a heap: an entry with another one is stale.
        u32 stamp{};
        State state{State::Free};
        bool dropped{};
    };

    struct Entry
    {
        Order order;
        u64 turn;
        u32 place;
        u32 stamp;

        // The greatest of a heap goes first.
        bool operator<(const Entry& other) const;
    };

    using Guard = std::unique_lock<std::mutex>;
    using Heap = xr_vector<Entry>;

    // Those that load, and those that make what is derived: what is made may take long and holds back nothing of what is
    // loaded.
    enum Kind : u8
    {
        Loaders,
        Makers,
        KINDS,
    };

    struct Crew
    {
        Heap queued;
        u32 most{};
        u32 in_play{};
        u32 at_work{};
        bool sent{}; // a job that has not begun
    };

    static Kind kind_of(const Order& order) { return order.priority == Priority::Derived ? Makers : Loaders; }
    [[nodiscard]] u32 most_of(const Crew& crew) const { return m_all ? crew.most : std::min(crew.most, crew.in_play); }

    // A job that loads one piece, the best there is when its turn comes.
    void run(Kind kind);
    // Sends the next one if there is something for it. It sends the one after it as it begins.
    void send(Kind kind);
    [[nodiscard]] Slot* slot_of(Ticket ticket);
    [[nodiscard]] const Slot* waiting(Ticket ticket);
    void enqueue(Heap& heap, u32 place, State state);
    bool any(Heap& heap);
    bool may_begin(Kind kind);
    u32 take(Heap& heap);
    void load(u32 place, Guard& guard);
    // Until its end or, given one, until that moment.
    bool finish(u32 place, Guard& guard, const std::chrono::steady_clock::time_point* until);
    void wait_for(u32 place, Guard& guard);
    // Empties the place and hands out the work, to be destroyed outside the lock.
    std::unique_ptr<Work> vacate(u32 place);
    template <typename Which>
    void drop_where(Which&& which);

    mutable std::mutex m_lock;
    std::condition_variable m_come;
    xr_vector<Slot> m_slots;
    xr_vector<u32> m_free;
    Crew m_crews[KINDS];
    Heap m_loaded;
    u64 m_turn{};
    xr_vector<TaskHandle> m_jobs; // that have not ended
    bool m_all{};
    u32 m_spare{}; // the loaders at what is only prefetched
    u32 m_pauses{};
};

// The one lane of the program. The engine starts it with the renderer and pumps it every frame.
Lane& lane();
} // namespace Assets
