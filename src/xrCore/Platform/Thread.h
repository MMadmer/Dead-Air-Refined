// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <atomic>
#include <chrono>
#include <string>

// Threads, what they sleep on and the processors they run on.
namespace Platform
{
enum class ThreadPriority
{
    lowest,
    below_normal,
    normal,
    above_normal,
    highest,
    time_critical,
};

// Of the calling thread. The name is UTF-8; a debugger and a profiler show it (Linux keeps its first fifteen bytes).
void set_thread_name(pcstr name);
[[nodiscard]] std::string thread_name();
// What the thread was named by set_thread_name, up to 63 bytes, or "": asks neither the heap nor the system, so a thread that
// fails may ask as well.
[[nodiscard]] pcstr given_thread_name() noexcept;
void set_thread_priority(ThreadPriority priority);
// Fast: the calling thread's work is waited for, and the system keeps it off the economical cores and clocks.
// Economical: it is there for them.
enum class ThreadPace
{
    fast,
    economical,
};
void set_thread_pace(ThreadPace pace);

[[nodiscard]] u32 thread_id() noexcept;

// Gives the rest of the slice to a thread that is ready to run. False: there was none.
bool yield() noexcept;

// Ends within a fraction of a millisecond of the time, where every other sleep ends with a tick of the scheduler.
void sleep_finely(std::chrono::nanoseconds time) noexcept;

// Sleeps while the word holds `value`, until it is woken or the time is out. May return with nothing changed.
constexpr u32 kForever = ~0u;
void wait(const std::atomic<u32>& word, u32 value, u32 milliseconds = kForever) noexcept;
void wake_one(const std::atomic<u32>& word) noexcept;
void wake_all(const std::atomic<u32>& word) noexcept;

// What one thread sleeps on until another has something for it. Raised before the thread sleeps it is not lost.
class Signal
{
    std::atomic<u32> m_raised{};

public:
    void raise() noexcept
    {
        if (!m_raised.exchange(1))
            wake_one(m_raised);
    }
    // Takes it down. False: it was not raised.
    bool wait(const u32 milliseconds = kForever) noexcept
    {
        if (m_raised.exchange(0))
            return true;
        Platform::wait(m_raised, 0, milliseconds);
        return m_raised.exchange(0);
    }
};

// A lock of one word that a thread holds alone. It is made before anything runs.
class Mutex
{
    void* m_word{};

public:
    constexpr Mutex() = default;
    void lock() noexcept;
    bool try_lock() noexcept;
    void unlock() noexcept;
};

// Runs work(context) on the calling thread and on up to `helpers` threads the system keeps for such work, and returns
// when every one that began has ended. One that has not begun by the time the caller is through is not waited for.
void run_with_helpers(u32 helpers, void (*work)(void* context), void* context);

struct Processors
{
    u32 threads{}; // what runs at once
    u32 cores{};
    u32 fast_cores{}; // of a processor with cores of several kinds, the ones of the fastest; else all of them
};
[[nodiscard]] Processors processors();
} // namespace Platform
