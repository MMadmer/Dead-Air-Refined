// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "ReadAhead.h"

#include "DiskFiles.h"
#include "Platform/Memory.h"
#include "Threading/TaskManager.hpp"
#include "xrCommon/xr_deque.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <iterator>
#include <mutex>

namespace
{
constexpr size_t MB = size_t(1) << 20;
constexpr size_t WISHES_AT_ONCE = 256;
// What the system is asked for in one call: enough to keep a disk of any kind busy, little enough for a pause not to wait
// for long.
constexpr size_t STEP = 16 * MB;
// With less than this left in the memory what is brought would drive out what is needed.
constexpr size_t MEMORY_LEFT = 512 * MB;

std::mutex s_lock;
std::condition_variable s_at_rest;
xr_deque<ReadAhead::Wish> s_wishes;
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
        TaskScheduler->AddJob(JobPriority::High, "read ahead", meet_wishes);
}

void meet_wishes()
{
    xr_vector<ReadAhead::Wish> wishes;
    {
        const std::lock_guard guard(s_lock);
        if (s_pauses)
        {
            s_job_sent = false;
            return;
        }
        const auto last = s_wishes.begin() + std::min(s_wishes.size(), WISHES_AT_ONCE);
        wishes.assign(std::make_move_iterator(s_wishes.begin()), std::make_move_iterator(last));
        s_wishes.erase(s_wishes.begin(), last);
        s_at_work = !wishes.empty();
    }
    {
        ReadAhead::Batch batch;
        for (const ReadAhead::Wish& wish : wishes)
            wish(batch);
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
    const CLocatorAPI::Place place = FS.place_of(name);
    Platform::Bytes bytes = place.archived;
    if (place.on_disk)
    {
        const Platform::FileMapping& opened = m_opened.emplace_back(DiskName(place.on_disk));
        bytes = {opened.data(), opened.size()};
    }
    if (bytes.empty())
        return;
    m_parts.push_back(place.packed ? bytes : bytes.first(std::min(bytes.size(), first)));
    if (more && !place.packed)
        m_more.emplace_back(bytes, std::move(more));
}

void Batch::bring()
{
    while (!m_parts.empty())
    {
        xr_vector<Platform::Bytes> parts = std::exchange(m_parts, {});
        const xr_vector<std::pair<Platform::Bytes, More>> asked = std::exchange(m_more, {});
        if (!fetch_all(parts))
            return;
        for (const auto& [file, more] : asked)
            more(*this, file);
    }
}

void add(Wish wish)
{
    const std::lock_guard guard(s_lock);
    s_wishes.push_back(std::move(wish));
    if (!s_job_sent)
        send_job();
}

Pause::Pause()
{
    std::unique_lock guard(s_lock);
    ++s_pauses;
    s_wishes.clear();
    s_at_rest.wait(guard, [] { return !s_at_work; });
}

Pause::~Pause()
{
    const std::lock_guard guard(s_lock);
    --s_pauses;
    if (!s_job_sent)
        send_job();
}
} // namespace ReadAhead
