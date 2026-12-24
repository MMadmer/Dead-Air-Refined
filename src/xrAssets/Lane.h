// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lane the game's data comes over (docs/dead-air/ASSETS.md). A piece of work is loaded by a job of the background - its
// file read and parsed, its device objects made - and finished on the game thread, step by step, within the time a frame
// gives. What is needed sooner goes first, what nobody needs any more is dropped.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Task.hpp"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace Assets
{
enum class Priority : u8
{
    Blocking, // the game stands until it comes
    Visible, // it is in the picture, something stands in for it
    Announced, // it will be needed in a moment
    Prefetch, // it may be needed; always leaves a loader for the others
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
    // The loaders beside the frames of a game in play; while a level loads there are as many as start allows.
    static constexpr u32 IN_PLAY = 2;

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

    // The game thread's. From here on so many pieces may be loaded at once; before it they wait for finish_now or
    // finish_all_of.
    void start(u32 loaders);
    // The last loader is waited for, what is not finished is dropped.
    void stop();
    void all_at_work(bool all);

    // From any thread.
    Ticket add(std::unique_ptr<Work> work, const Order& order);
    // Moves it forward to the order's priority and need, never back, and makes it its owner's if it names one. False: the
    // ticket is of nothing any more.
    bool raise(Ticket ticket, const Order& order);
    [[nodiscard]] bool pending(Ticket ticket) const;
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

    // A loader: a job that loads one piece, the best there is when its turn comes.
    void run(bool spare);
    // Sends the next loader if there is something for it. It sends the one after it as it begins.
    void send();
    [[nodiscard]] Slot* slot_of(Ticket ticket);
    void enqueue(Heap& heap, u32 place, State state);
    bool any(Heap& heap);
    bool may_begin();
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
    Heap m_queued;
    Heap m_loaded;
    u64 m_turn{};
    // The loaders that have not ended, and whether one of the two kinds has been sent and has not begun: one for what is
    // needed, one for what is only prefetched.
    xr_vector<TaskHandle> m_loaders;
    bool m_sent[2]{};
    u32 m_most{};
    u32 m_allowed{IN_PLAY};
    u32 m_loading{};
    u32 m_spare{}; // of m_loading
    u32 m_pauses{};
};

// The one lane of the program. The engine starts it with the renderer and pumps it every frame.
Lane& lane();
} // namespace Assets
