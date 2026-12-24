// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_random.h"

#include <atomic>

// Which of several alike - the recordings of one sound - is taken next: any of them but the one that was taken last. It
// stands beside the list of them and may be asked from any thread.
class AnyButLast
{
    static_assert(std::atomic_ref<u32>::required_alignment <= alignof(u32));
    mutable u32 m_last{ u32(-1) };

public:
    // `count` is how many there are, one at least.
    [[nodiscard]] u32 next(u32 count) const
    {
        const std::atomic_ref last(m_last);
        const u32 before = last.load(std::memory_order_relaxed);
        const bool known = before < count && count > 1;
        u32 take = count > 1 ? u32(::Random.randI(int(known ? count - 1 : count))) : 0;
        if (known && take >= before)
            ++take;
        last.store(take, std::memory_order_relaxed);
        return take;
    }
    // Somebody has chosen that one himself.
    void played(u32 take) const { std::atomic_ref(m_last).store(take, std::memory_order_relaxed); }
};
