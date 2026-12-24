// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Lock.hpp"

namespace
{
LockWait s_waits[LOCK_WAITS];
}

const LockWait* lock_waits() noexcept { return s_waits; }

void Lock::wait_and_lock(const u32 self) noexcept
{
    for (size_t i = 0; i < LOCK_WAITS; ++i)
    {
        LockWait& wait = s_waits[(self / 4 + i) % LOCK_WAITS];
        u32 nobody = 0;
        if (!wait.thread.compare_exchange_strong(nobody, self, std::memory_order_acquire, std::memory_order_relaxed))
            continue;
        wait.owner.store(&m_owner, std::memory_order_relaxed);
        m_lock.lock();
        wait.owner.store(nullptr, std::memory_order_relaxed);
        wait.thread.store(0, std::memory_order_release);
        return;
    }
    m_lock.lock();
}

void Lock::Enter() noexcept
{
    const u32 self = Platform::thread_id();
    if (m_owner.load(std::memory_order_relaxed) != self)
    {
        if (!m_lock.try_lock())
            wait_and_lock(self);
        m_owner.store(self, std::memory_order_relaxed);
    }
    ++m_depth;
}

bool Lock::TryEnter() noexcept
{
    const u32 self = Platform::thread_id();
    if (m_owner.load(std::memory_order_relaxed) != self)
    {
        if (!m_lock.try_lock())
            return false;
        m_owner.store(self, std::memory_order_relaxed);
    }
    ++m_depth;
    return true;
}

void Lock::Leave() noexcept
{
    VERIFY(m_owner.load(std::memory_order_relaxed) == Platform::thread_id());
    if (--m_depth)
        return;
    m_owner.store(0, std::memory_order_relaxed);
    m_lock.unlock();
}
