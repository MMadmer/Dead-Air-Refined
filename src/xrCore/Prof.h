// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What every thread does, as zones on a line of time. A zone is a scope with a name. While something records, the begin
// and the end of each are written into a ring of the thread's own, without a lock; while nothing does, a zone is a load
// and a branch. The rings hold the last thousands of zones of every thread, so what led to a slow frame can be read after
// it (src/xrEngine/Profile).
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <atomic>
#include <type_traits>
#include <typeinfo>

namespace Prof
{
struct Event
{
    u64 at;    // CPU::QPC
    pcstr zone; // null: the zone begun last ends
};

// What a thread wrote, oldest first.
struct Lane
{
    xr_string thread;
    xr_vector<Event> events;
};

inline std::atomic<u32> recorders{};

[[nodiscard]] inline bool recording() { return recorders.load(std::memory_order_relaxed) != 0; }
// Every start of a recording is followed by one stop.
void record(bool on);

// Writes an event of the calling thread.
void write(pcstr zone);

// A copy of a text that lives as long as the program, one for equal texts. Takes a lock.
[[nodiscard]] pcstr keep(pcstr kind, pcstr name);

// The name of a class, without the word before it.
[[nodiscard]] pcstr name_of(const std::type_info& type);

// The events between two moments, for every thread that had any. What a thread overwrites meanwhile is left out.
void read(u64 from, u64 to, xr_vector<Lane>& lanes);

class Zone final
{
public:
    // The name must live as long as the program.
    explicit Zone(const pcstr name) : m_on(recording())
    {
        if (m_on) [[unlikely]]
            write(name);
    }

    // The name is copied while something records: for zones that are rare or long.
    Zone(const pcstr kind, const pcstr name) : m_on(recording())
    {
        if (m_on) [[unlikely]]
            write(keep(kind, name));
    }

    // By the class whose object works.
    explicit Zone(const std::type_info& type) : m_on(recording())
    {
        if (m_on) [[unlikely]]
            write(name_of(type));
    }

    // By the class of the object that works, which is looked up only while something records.
    template <typename T>
        requires std::is_polymorphic_v<T>
    explicit Zone(const T& object) : m_on(recording())
    {
        if (m_on) [[unlikely]]
            write(name_of(typeid(object)));
    }

    ~Zone()
    {
        if (m_on) [[unlikely]]
            write(nullptr);
    }

    Zone(const Zone&) = delete;
    Zone& operator=(const Zone&) = delete;

private:
    const bool m_on;
};
} // namespace Prof
