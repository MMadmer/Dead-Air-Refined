#pragma once

#include "xrCore/xrMemory.h"

// The engine's heap for the containers. It constructs nothing by itself: what an allocator lacks the library does its own
// way, and for plain data that is one copy of the memory instead of a call an element.
template <typename T>
class xalloc
{
public:
    using value_type = T;

    xalloc() = default;
    template <class Other>
    xalloc(const xalloc<Other>&) noexcept
    {
    }

    [[nodiscard]] static T* allocate(const size_t n) { return xr_alloc<T>(n); }
    static void deallocate(T* p, const size_t /*n*/) noexcept { xr_free(p); }

    template <class Other>
    bool operator==(const xalloc<Other>&) const noexcept
    {
        return true;
    }
};
