// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <atomic>
#include <shared_mutex>

#include <emmintrin.h>

// Many read, one writes, and who writes is not passed by those who read. std::shared_mutex lets readers in for as long as one of
// them is inside: a writer beside threads that ask without a pause waited for milliseconds.
class SharedLock
{
    std::shared_mutex m_mutex;
    std::atomic<unsigned> m_writers{};

public:
    SharedLock() = default;
    SharedLock(const SharedLock&) = delete;
    SharedLock& operator=(const SharedLock&) = delete;

    void lock()
    {
        if (m_mutex.try_lock())
            return;
        m_writers.fetch_add(1, std::memory_order_relaxed);
        m_mutex.lock();
        m_writers.fetch_sub(1, std::memory_order_relaxed);
    }

    bool try_lock() { return m_mutex.try_lock(); }
    void unlock() { m_mutex.unlock(); }

    // Steps aside for some microseconds at most: the time a waiting thread needs to wake.
    void lock_shared()
    {
        for (int turn = 0; turn < 256 && m_writers.load(std::memory_order_relaxed); ++turn)
            _mm_pause();
        m_mutex.lock_shared();
    }

    bool try_lock_shared() { return m_mutex.try_lock_shared(); }
    void unlock_shared() { m_mutex.unlock_shared(); }
};
