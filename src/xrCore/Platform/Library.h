// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <utility>

namespace Platform
{
// A library that is loaded while the program runs, and let go with this object. One that is not there is `false`.
class Library
{
public:
    Library() = default;
    // By its name alone: a library of the system. By a path: that file.
    explicit Library(pcstr name);
    ~Library();

    Library(Library&& other) noexcept : m_handle(std::exchange(other.m_handle, nullptr)) {}
    Library& operator=(Library&& other) noexcept
    {
        std::swap(m_handle, other.m_handle);
        return *this;
    }

    [[nodiscard]] explicit operator bool() const { return m_handle; }

    // The function of that name, or null.
    template <typename Function>
    [[nodiscard]] Function find(pcstr name) const
    {
        return reinterpret_cast<Function>(find_symbol(name));
    }

private:
    [[nodiscard]] void* find_symbol(pcstr name) const;

    void* m_handle{};
};
} // namespace Platform
