// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Lock.hpp"

class ScopeLock : Noncopyable
{
    Lock& m_lock;

public:
    explicit ScopeLock(Lock* lock) noexcept : m_lock(*lock) { m_lock.Enter(); }
    ~ScopeLock() { m_lock.Leave(); }
};
