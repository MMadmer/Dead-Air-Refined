// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Lock.hpp"

void Lock::Enter() noexcept
{
    const u32 self = Platform::thread_id();
    if (m_owner.load(std::memory_order_relaxed) != self)
    {
        m_lock.lock();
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
