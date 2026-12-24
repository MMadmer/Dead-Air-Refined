// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Sampler.h"

#include "xrCore/Platform/Memory.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Platform/WatchedThread.h"

#include <algorithm>
#include <atomic>
#include <optional>
#include <stop_token>
#include <thread>

namespace Platform
{
namespace
{
constexpr u32 kMostSamples = 120000;
constexpr u32 kMostThreads = 256;
constexpr u32 kMostHertz = 1000;
constexpr u32 kMostHertzOfAll = 250;
constexpr u32 kRoundsOfTable = 64; // between two searches for new threads

struct Sampling
{
    // Pages of their own, taken before the first look: a container that grows while a thread stands still may wait for a
    // lock that this thread alone can release, and the program would hang on its own profiler.
    StackSample* samples{};
    std::atomic<u32> count{};
    std::atomic<u32> rounds{};
    std::atomic<u64> refused{};

    SampledThread threads[kMostThreads]{};
    WatchedThread watched[kMostThreads];
    std::atomic<u32> thread_count{};
    bool every_thread{};

    std::optional<Pace> pace;
    std::jthread looker;
};
Sampling s_sampling;

bool watch(const u32 id)
{
    const u32 place = s_sampling.thread_count;
    if (place == kMostThreads)
        return false;
    WatchedThread thread(id);
    if (!thread)
        return false;
    SampledThread& told = s_sampling.threads[place];
    told = {id};
    thread.name().copy(told.name, sizeof(told.name) - 1);
    s_sampling.watched[place] = std::move(thread);
    s_sampling.thread_count = place + 1;
    return true;
}

// No thread stands still meanwhile, so the system may take what locks it wants.
void watch_new_threads()
{
    for (const u32 id : threads_of_program())
    {
        const std::span known(s_sampling.threads, s_sampling.thread_count.load());
        if (id != thread_id() && std::ranges::find(known, id, &SampledThread::id) == known.end())
            watch(id);
    }
}

void take_sample(const u32 place)
{
    const u32 count = s_sampling.count;
    if (count == kMostSamples)
        return;
    StackSample& sample = s_sampling.samples[count];
    sample.depth = 0;
    sample.thread = static_cast<u16>(place);
    if (!s_sampling.watched[place].walk(sample))
        ++s_sampling.refused;
    else if (sample.depth)
        s_sampling.count = count + 1;
}

void take_samples(const std::stop_token stop)
{
    set_thread_name("Sampler");
    set_thread_priority(ThreadPriority::time_critical);
    while (!stop.stop_requested() && s_sampling.count < kMostSamples)
    {
        s_sampling.pace->wait();
        if (s_sampling.every_thread && s_sampling.rounds % kRoundsOfTable == 0)
            watch_new_threads();
        ++s_sampling.rounds;
        for (u32 place = 0; place < s_sampling.thread_count; ++place)
            take_sample(place);
    }
}

bool take_room()
{
    if (s_sampling.samples)
        return true;
    constexpr size_t bytes = sizeof(StackSample) * kMostSamples;
    void* const pages = reserve_pages(bytes);
    if (!pages)
        return false;
    if (!commit_pages(pages, bytes))
    {
        release_pages(pages, bytes);
        return false;
    }
    s_sampling.samples = static_cast<StackSample*>(pages);
    return true;
}
} // namespace

bool start_sampling(const u32 hertz, const bool every_thread)
{
    if (sampling() || !take_room())
        return false;
    s_sampling.thread_count = 0;
    s_sampling.count = 0;
    s_sampling.rounds = 0;
    s_sampling.refused = 0;
    s_sampling.every_thread = every_thread;
    if (!every_thread && !watch(thread_id()))
        return false;
    if (!s_sampling.pace.emplace(1000000 / std::clamp(hertz, 1u, every_thread ? kMostHertzOfAll : kMostHertz)))
        return false;
    s_sampling.looker = std::jthread(take_samples);
    return true;
}

void stop_sampling()
{
    if (!sampling())
        return;
    s_sampling.looker.request_stop();
    s_sampling.looker.join();
    // The names stay for the report.
    for (WatchedThread& thread : s_sampling.watched)
        thread = {};
}

bool sampling() noexcept { return s_sampling.looker.joinable(); }

StackSamples stack_samples() noexcept
{
    return {{s_sampling.samples, s_sampling.count.load()}, {s_sampling.threads, s_sampling.thread_count.load()},
        s_sampling.every_thread, s_sampling.rounds, s_sampling.refused};
}
} // namespace Platform
