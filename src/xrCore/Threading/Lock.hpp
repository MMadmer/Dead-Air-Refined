// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <atomic>

#include "Common/Noncopyable.hpp"
#include "xrCore/Platform/Thread.h"

// A lock the thread that holds it may take again. Two words and a counter in place, no kernel object and no heap:
// the platform's lock with its owner beside it.
class Lock
{
    Platform::Mutex m_lock;
    std::atomic<u32> m_owner{};
    u32 m_depth{};

public:
    constexpr Lock() = default;

    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

    // What holds a lock moves; the lock itself is new where it goes.
    Lock(Lock&&) noexcept {}
    Lock& operator=(Lock&&) noexcept { return *this; }

    void Enter() noexcept;
    bool TryEnter() noexcept;
    void Leave() noexcept;

    bool IsLocked() const noexcept { return m_owner.load(std::memory_order_relaxed) != 0; }

private:
    void wait_and_lock(u32 self) noexcept;
};

// A thread that stands before a lock, and where the lock keeps its owner: what a report of a frozen program tells of who
// waits for whom. It is read from another process, the threads standing still.
struct LockWait
{
    std::atomic<u32> thread; // 0: the place is free
    std::atomic<const std::atomic<u32>*> owner;
};
// As many threads at once are told of.
constexpr size_t LOCK_WAITS = 64;
const LockWait* lock_waits() noexcept;
