// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Lock.hpp"

static_assert(sizeof(SRWLOCK) == sizeof(void*));

void Lock::Enter() noexcept
{
    const u32 self = GetCurrentThreadId();
    if (m_owner.load(std::memory_order_relaxed) != self)
    {
        AcquireSRWLockExclusive(reinterpret_cast<SRWLOCK*>(&m_lock));
        m_owner.store(self, std::memory_order_relaxed);
    }
    ++m_depth;
}

bool Lock::TryEnter() noexcept
{
    const u32 self = GetCurrentThreadId();
    if (m_owner.load(std::memory_order_relaxed) != self)
    {
        if (!TryAcquireSRWLockExclusive(reinterpret_cast<SRWLOCK*>(&m_lock)))
            return false;
        m_owner.store(self, std::memory_order_relaxed);
    }
    ++m_depth;
    return true;
}

void Lock::Leave() noexcept
{
    VERIFY(m_owner.load(std::memory_order_relaxed) == GetCurrentThreadId());
    if (--m_depth)
        return;
    m_owner.store(0, std::memory_order_relaxed);
    ReleaseSRWLockExclusive(reinterpret_cast<SRWLOCK*>(&m_lock));
}
