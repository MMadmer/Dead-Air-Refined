// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <atomic>

#include "Common/Noncopyable.hpp"

// A lock the thread that holds it may take again. Two words and a counter in place, no kernel object and no heap:
// a slim reader-writer lock used exclusively, with its owner beside it.
class Lock
{
    void* m_lock{};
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
};
