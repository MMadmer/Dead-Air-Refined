// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The look from outside at what the threads are doing (Platform/Sampler.h), which the profiler of the console counts.
#include "xrCore/xrCore.h"
#include "xrCore/Debug/StackTrace.h"
#include "xrCore/Platform/Fault.h"
#include "xrCore/Platform/Sampler.h"
#include "xrCore/Platform/Thread.h"

#include "check.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string_view>
#include <thread>

namespace
{
// Works until so many samples are taken, or so long that none will come.
void work_until(const size_t samples)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    volatile u32 work{};
    while (Platform::stack_samples().samples.size() < samples && std::chrono::steady_clock::now() < end)
        work = work + 1;
}

void check_samples(const Platform::StackSamples& taken)
{
    for (const Platform::StackSample& sample : taken.samples)
    {
        CHECK(sample.depth && sample.depth <= Platform::StackSample::kFrames, "%u frames", u32(sample.depth));
        CHECK(sample.thread < taken.threads.size());
        CHECK(sample.frames[0]);
    }
}
} // namespace

TEST(sampler, the_thread_that_asks_is_looked_at_until_it_says_stop)
{
    CHECK(!Platform::sampling());
    CHECK(Platform::start_sampling(1000, false));
    CHECK(Platform::sampling());
    CHECK(!Platform::start_sampling(1000, false));
    work_until(20);
    Platform::stop_sampling();
    CHECK(!Platform::sampling());

    const Platform::StackSamples taken = Platform::stack_samples();
    CHECK(taken.samples.size() >= 20, "%zu samples", taken.samples.size());
    CHECK(!taken.every_thread && taken.threads.size() == 1);
    CHECK(taken.threads[0].id == Platform::thread_id());
    check_samples(taken);

    Platform::stop_sampling();
    CHECK(Platform::stack_samples().samples.size() == taken.samples.size());
}

TEST(sampler, every_thread_is_looked_at_and_named)
{
    Platform::Signal named, done;
    std::jthread waits([&] {
        Platform::set_thread_name("it waits");
        named.raise();
        done.wait();
    });
    named.wait();
    CHECK(Platform::start_sampling(250, true));
    work_until(200);
    Platform::stop_sampling();
    done.raise();

    const Platform::StackSamples taken = Platform::stack_samples();
    CHECK(taken.every_thread && taken.rounds);
    CHECK(taken.threads.size() >= 2, "%zu threads", taken.threads.size());
    CHECK(std::ranges::find(taken.threads, Platform::thread_id(), &Platform::SampledThread::id) != taken.threads.end());
    const auto called = [&](std::string_view name) {
        return std::ranges::count_if(taken.threads, [&](const auto& thread) { return thread.name == name; });
    };
    CHECK(called("it waits") == 1);
    CHECK(called("Sampler") == 0);
    check_samples(taken);
}

TEST(sampler, a_place_nobody_knows_has_no_name_and_no_line)
{
    const Platform::CodeNames names;
    const Platform::CodePlace place = names.place(0);
    CHECK(place.module.empty() && place.function.empty());
    CHECK(!Platform::is_wait(place));
    CHECK(names.line(0).line == 0);
    // Only the system's own functions put a thread to sleep, whatever the game calls its own.
    CHECK(!Platform::is_wait({"xrEngine", "WaitForSingleObject"}));
}

// What the log is told of a freeze when no reporter runs.
TEST(sampler, another_thread_is_looked_at_and_goes_on)
{
    std::atomic<u32> number{};
    std::atomic<bool> over{};
    std::thread held([&]
    {
        number = Platform::thread_id();
        while (!over)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    while (!number)
        std::this_thread::yield();

    struct Seen
    {
        u64 instruction{};
        size_t frames{};
    } seen;
    CHECK(Platform::look_at_thread(number, [](const Platform::ThreadState& state, const u64 instruction, void* to)
    {
        *static_cast<Seen*>(to) = {instruction, BuildStackTrace(state, 64).size()};
    }, &seen));
    CHECK(seen.instruction && seen.frames > 1, "%zu frames", seen.frames);
    CHECK(LogStackTrace(number, "[test] a thread that sleeps"));
    over = true;
    held.join();
    CHECK(!Platform::look_at_thread(Platform::thread_id(), [](const Platform::ThreadState&, u64, void*) {}, nullptr),
        "a thread does not stop itself");
}
