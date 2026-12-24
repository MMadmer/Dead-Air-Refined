// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "ReadAhead.h"

#include "DiskFiles.h"
#include "Platform/Memory.h"
#include "Threading/TaskManager.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace
{
constexpr size_t MB = size_t(1) << 20;
// What the system is asked for in one call: enough to keep a disk of any kind busy, little enough for a pause not to wait
// for long.
constexpr size_t STEP = 16 * MB;
// The wishes that are met together, unless fewer of them name a step: enough for the first bytes of their files to come at
// once, few enough for a more urgent wish not to wait for long.
constexpr size_t WISHES_AT_ONCE = 64;
// With less than this left in the memory what is brought would drive out what is needed.
constexpr size_t MEMORY_LEFT = 512 * MB;

struct Queued
{
    ReadAhead::Rank rank;
    u64 turn;
    ReadAhead::Wish wish;

    // The greatest of a heap goes first.
    bool operator<(const Queued& other) const
    {
        if (rank.place != other.rank.place)
            return rank.place > other.rank.place;
        if (rank.need != other.rank.need)
            return rank.need < other.rank.need;
        return turn > other.turn;
    }
};

std::mutex s_lock;
std::condition_variable s_at_rest;
xr_vector<Queued> s_wishes; // a heap
u64 s_turn{};
bool s_job_sent{};
bool s_at_work{};
std::atomic<u32> s_pauses{};

// False: the rest is left to those who read it.
bool fetch(xr_vector<Platform::Bytes>& step)
{
    if (s_pauses.load(std::memory_order_relaxed) || Platform::available_memory() < MEMORY_LEFT)
        return false;
    Platform::fetch_mapped_pages(step);
    step.clear();
    return true;
}

bool fetch_all(xr_vector<Platform::Bytes>& parts)
{
    // The way they lie, so that a disk with a head goes over them once.
    std::sort(parts.begin(), parts.end(),
        [](Platform::Bytes a, Platform::Bytes b) { return std::less<>()(a.data(), b.data()); });
    xr_vector<Platform::Bytes> step;
    size_t room = STEP;
    for (Platform::Bytes part : parts)
    {
        while (!part.empty())
        {
            const Platform::Bytes now = part.first(std::min(part.size(), room));
            step.push_back(now);
            part = part.subspan(now.size());
            room -= now.size();
            if (room)
                continue;
            if (!fetch(step))
                return false;
            room = STEP;
        }
    }
    return step.empty() || fetch(step);
}

void meet_wishes();

// The lock is held.
void send_job()
{
    s_job_sent = !s_wishes.empty() && !s_pauses;
    if (s_job_sent)
        TaskScheduler->AddServiceJob(JobPriority::High, "read ahead", meet_wishes);
}

// The most urgent one. Empty: there is none, or a pause is wanted.
ReadAhead::Wish next_wish()
{
    const std::lock_guard guard(s_lock);
    if (s_pauses || s_wishes.empty())
        return {};
    std::pop_heap(s_wishes.begin(), s_wishes.end());
    ReadAhead::Wish wish = std::move(s_wishes.back().wish);
    s_wishes.pop_back();
    return wish;
}

void meet_wishes()
{
    {
        const std::lock_guard guard(s_lock);
        if (s_pauses)
        {
            s_job_sent = false;
            return;
        }
        s_at_work = true;
    }
    {
        ReadAhead::Batch batch;
        for (size_t met = 0; met < WISHES_AT_ONCE && batch.named() < STEP; ++met)
        {
            const ReadAhead::Wish wish = next_wish();
            if (!wish)
                break;
            wish(batch);
        }
        batch.bring();
    }
    const std::lock_guard guard(s_lock);
    s_at_work = false;
    s_at_rest.notify_all();
    send_job();
}
} // namespace

namespace ReadAhead
{
void Batch::file(pcstr name, size_t first, More more)
{
    if (s_pauses.load(std::memory_order_relaxed))
        return;
    const CLocatorAPI::Place place = FS.place_of(name);
    Platform::Bytes bytes = place.archived;
    if (place.on_disk)
    {
        const Platform::FileMapping& opened = m_opened.emplace_back(DiskName(place.on_disk));
        bytes = {opened.data(), opened.size()};
    }
    if (bytes.empty())
        return;
    part(place.packed ? bytes : bytes.first(std::min(bytes.size(), first)));
    if (more && !place.packed)
        m_more.emplace_back(bytes, std::move(more));
}

void Batch::bring()
{
    while (!m_parts.empty())
    {
        m_named = 0;
        xr_vector<Platform::Bytes> parts = std::exchange(m_parts, {});
        const xr_vector<std::pair<Platform::Bytes, More>> asked = std::exchange(m_more, {});
        if (!fetch_all(parts))
            return;
        for (const auto& [file, more] : asked)
            more(*this, file);
    }
}

void add(const Rank& rank, Wish wish)
{
    const std::lock_guard guard(s_lock);
    s_wishes.push_back({rank, ++s_turn, std::move(wish)});
    std::push_heap(s_wishes.begin(), s_wishes.end());
    if (!s_job_sent)
        send_job();
}

Pause::Pause()
{
    std::unique_lock guard(s_lock);
    ++s_pauses;
    s_at_rest.wait(guard, [] { return !s_at_work; });
    // With those the last wish has left.
    s_wishes.clear();
}

Pause::~Pause()
{
    const std::lock_guard guard(s_lock);
    --s_pauses;
    if (!s_job_sent)
        send_job();
}
} // namespace ReadAhead
