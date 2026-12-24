// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"
#include "xrCore/Platform/Thread.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

// What the sampler (Sampler.h) asks of the system. Nothing else needs it.
namespace Platform
{
struct StackSample;

[[nodiscard]] std::vector<u32> threads_of_program();

// A thread of this program, held open so that its stack can be read. One the system keeps to itself is `false`.
class WatchedThread
{
public:
    WatchedThread() = default;
    explicit WatchedThread(u32 id);
    ~WatchedThread();
    WatchedThread(WatchedThread&& other) noexcept
        : m_id(std::exchange(other.m_id, 0)), m_handle(std::exchange(other.m_handle, nullptr))
    {
    }
    WatchedThread& operator=(WatchedThread&& other) noexcept
    {
        std::swap(m_id, other.m_id);
        std::swap(m_handle, other.m_handle);
        return *this;
    }

    [[nodiscard]] explicit operator bool() const { return m_id; }
    [[nodiscard]] std::string name() const;

    // Fills the depth and the frames; the depth is 0 where the stack says nothing. The thread stands still meanwhile, and
    // may hold any lock: neither memory nor a lock is taken here. False: the system did not let it be looked at.
    bool walk(StackSample& sample) const;

private:
    u32 m_id{};
    void* m_handle{};
};

// Lets a thread go on once in so many microseconds, however long it worked in between.
class Pace
{
public:
    explicit Pace(const u32 microseconds) : m_period(microseconds), m_next(std::chrono::steady_clock::now()) {}

    void wait()
    {
        // A round that took longer than its time is not made up for.
        const auto now = std::chrono::steady_clock::now();
        m_next = std::max(m_next + m_period, now);
        sleep_finely(m_next - now);
    }

private:
    std::chrono::microseconds m_period;
    std::chrono::steady_clock::time_point m_next;
};
} // namespace Platform
