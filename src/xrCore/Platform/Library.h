// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <functional>
#include <string>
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

    // The file of that name in the program's own folder, and no other one; what it needs itself is looked for there first.
    [[nodiscard]] static Library beside_program(pcstr name);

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

    // The library stays in the process for as long as the program runs, whatever becomes of this object: its threads and
    // what it was given may live longer than whoever loaded it.
    void stay_loaded() const;

    // Gives the library's own calls of the functions of another one, `of`, to other functions: `chosen` is asked for each of
    // them by its name, and null leaves a call as it is. Answers how many go elsewhere now. Where a library does not say whose
    // a function is (Linux), it is asked for all of them.
    u32 redirect_calls(pcstr of, const std::function<void*(pcstr)>& chosen) const;

private:
    explicit Library(void* handle) : m_handle(handle) {}

    [[nodiscard]] void* find_symbol(pcstr name) const;

    void* m_handle{};
};

// The program's file or a library's, and where it begins in memory.
struct LoadedFile
{
    std::string path; // empty when the address lies in none
    uintptr_t start{};
};
[[nodiscard]] LoadedFile file_of(const void* address);
} // namespace Platform
