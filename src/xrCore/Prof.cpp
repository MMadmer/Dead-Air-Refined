// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Prof.h"

#include "Cpu.h"
#include "Platform/Thread.h"
#include "Threading/ScopeLock.hpp"

#include <algorithm>
#include <array>
#include <set>

namespace
{
using Prof::Event;

constexpr u64 KEPT = 1 << 17; // events of a thread
// A ring for every thread that writes at once: those of the scheduler on the largest processor it takes, 128, and as many
// more of their own.
constexpr size_t RINGS = 256;

struct Cell
{
    std::atomic<u64> at;
    std::atomic<pcstr> zone;
};

struct Ring
{
    alignas(64) std::atomic<u64> head; // events written
    u64 first;                         // the first one of the thread that writes now
    bool taken;
    xr_string thread;
    std::array<Cell, KEPT> cells;
};

// The lock is for the list of the rings and for whose they are. Rings are never freed: one whose thread has ended is
// taken by the next thread.
Lock s_lock;
std::array<Ring*, RINGS> s_rings;
size_t s_count;

struct Writer
{
    Ring* ring;
    bool refused;

    void take()
    {
        find_ring();
        if (refused)
            Msg("! [profiler] no ring is left for the thread %s %u: it is not in the profile", Platform::given_thread_name(), Platform::thread_id());
    }

    void find_ring()
    {
        ScopeLock lock(&s_lock);
        const auto end = s_rings.begin() + s_count;
        const auto free = std::find_if(s_rings.begin(), end, [](const Ring* it) { return !it->taken; });
        if (free != end)
            ring = *free;
        else if (s_count < RINGS)
            ring = s_rings[s_count++] = xr_new<Ring>();
        else
        {
            refused = true;
            return;
        }
        ring->taken = true;
        ring->first = ring->head.load(std::memory_order_relaxed);
        ring->thread = Platform::thread_name().c_str();
    }

    ~Writer()
    {
        if (!ring)
            return;
        ScopeLock lock(&s_lock);
        ring->taken = false;
        // The ring may already be another thread's when a destructor of this one still has a zone.
        ring = nullptr;
        refused = true;
    }
};

thread_local Writer t_writer{};

Lock s_names_lock;
} // namespace

void Prof::record(const bool on)
{
    if (on)
        recorders.fetch_add(1, std::memory_order_relaxed);
    else
        recorders.fetch_sub(1, std::memory_order_relaxed);
}

void Prof::write(const pcstr zone)
{
    if (!t_writer.ring) [[unlikely]]
    {
        if (!t_writer.refused)
            t_writer.take();
        if (!t_writer.ring)
            return;
    }

    Ring& ring = *t_writer.ring;
    const u64 head = ring.head.load(std::memory_order_relaxed);
    // Pairs with the fence of a reader: whoever sees the new event sees that the old one is gone.
    std::atomic_thread_fence(std::memory_order_release);
    Cell& cell = ring.cells[head % KEPT];
    cell.at.store(CPU::QPC(), std::memory_order_relaxed);
    cell.zone.store(zone, std::memory_order_relaxed);
    ring.head.store(head + 1, std::memory_order_release);
}

pcstr Prof::name_of(const std::type_info& type)
{
    const pcstr name = type.name();
    const pcstr space = strchr(name, ' ');
    return space ? space + 1 : name;
}

pcstr Prof::keep(const pcstr kind, const pcstr name)
{
    static std::set<xr_string> names;
    xr_string text = kind;
    if (name && name[0])
        (text += ' ') += name;
    ScopeLock lock(&s_names_lock);
    return names.insert(std::move(text)).first->c_str();
}

void Prof::read(const u64 from, const u64 to, xr_vector<Lane>& lanes)
{
    lanes.clear();
    ScopeLock lock(&s_lock);
    for (size_t r = 0; r < s_count; ++r)
    {
        const Ring& ring = *s_rings[r];
        const auto at = [&ring](const u64 index) { return ring.cells[index % KEPT].at.load(std::memory_order_relaxed); };

        const u64 head = ring.head.load(std::memory_order_acquire);
        u64 first = std::max(ring.first, head > KEPT ? head - KEPT : 0);
        for (u64 count = head - first; count;)
        {
            const u64 half = count / 2;
            if (at(first + half) < from)
            {
                first += half + 1;
                count -= half + 1;
            }
            else
                count = half;
        }

        Lane lane;
        for (u64 i = first; i < head; ++i)
            lane.events.push_back({at(i), ring.cells[i % KEPT].zone.load(std::memory_order_relaxed)});

        std::atomic_thread_fence(std::memory_order_acquire);
        const u64 now = ring.head.load(std::memory_order_relaxed);
        if (now >= first + KEPT)
        {
            const u64 gone = std::min<u64>(now - KEPT + 1 - first, lane.events.size());
            lane.events.erase(lane.events.begin(), lane.events.begin() + gone);
        }
        while (!lane.events.empty() && lane.events.back().at > to)
            lane.events.pop_back();
        if (lane.events.empty())
            continue;
        lane.thread = ring.thread;
        lanes.push_back(std::move(lane));
    }
}
