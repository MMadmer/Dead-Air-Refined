// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scheduler: tasks of the frame, jobs of the background, what follows what, and who runs it.
#include "xrCore/xrCore.h"
#include "xrCore/Threading/ParallelFor.hpp"

#include "check.h"

#include <immintrin.h>

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
// Waits without lending this thread to the scheduler, as Wait would. False: ten seconds were not enough.
template <typename Done>
bool comes_true(const Done& done)
{
    const tests::Stopwatch watch;
    while (!done())
    {
        if (watch.ms() > 10000.)
            return false;
        std::this_thread::yield();
    }
    return true;
}

bool ended(TaskManager& scheduler, const TaskHandle handle)
{
    return comes_true([&] { return scheduler.IsFinished(handle); });
}

// Takes every thread of the background: a job of the highest priority on each of them, held until it is let go.
class HeldBackground
{
    TaskManager& m_scheduler;
    std::vector<std::atomic<bool>> m_open;
    std::vector<TaskHandle> m_jobs;
    std::atomic<size_t> m_held{};

public:
    explicit HeldBackground(TaskManager& scheduler)
        : m_scheduler(scheduler), m_open(scheduler.GetThreadsCount() - scheduler.GetWorkersCount())
    {
        for (std::atomic<bool>& open : m_open)
        {
            m_jobs.push_back(scheduler.AddJob(JobPriority::High, "held", [this, &open] {
                ++m_held;
                while (!open)
                    std::this_thread::yield();
            }));
        }
        CHECK(comes_true([this] { return m_held == m_open.size(); }), "%zu of %zu", m_held.load(), m_open.size());
    }
    ~HeldBackground()
    {
        let_go();
        for (const TaskHandle job : m_jobs)
            ended(m_scheduler, job);
    }

    void let_go(const size_t count = size_t(-1))
    {
        for (size_t i = 0; i < std::min(count, m_open.size()); ++i)
            m_open[i] = true;
    }
};
} // namespace

TEST(jobs, a_loop_runs_every_index_once)
{
    xr_vector<std::atomic<u32>> hits(100000);
    TaskScheduler->ForEachIndex("test", hits.size(), [&](size_t i) { ++hits[i]; });
    u32 wrong = 0;
    for (const auto& h : hits)
        wrong += h != 1;
    CHECK(!wrong, "%u of %zu", wrong, hits.size());
}

TEST(jobs, a_task_ends_after_all_it_was_given)
{
    for (u32 round = 0; round < 2000; ++round)
    {
        std::atomic<u32> done{};
        const TaskHandle parent = TaskScheduler->AddTask("parent", [&done](const TaskHandle self) {
            for (u32 i = 0; i < 8; ++i)
            {
                TaskScheduler->AddTask("child", self, [&done](const TaskHandle child) {
                    TaskScheduler->AddTask("grandchild", child, [&done] { ++done; });
                    ++done;
                });
            }
        });
        TaskScheduler->Wait(parent);
        CHECK(TaskScheduler->IsFinished(parent));
        CHECK(done == 16, "%u in round %u", done.load(), round);
    }
}

TEST(jobs, loops_run_within_loops)
{
    std::atomic<u32> sum{};
    TaskScheduler->ForEachIndex("outer", 64, [&sum](size_t) {
        TaskScheduler->ForEachIndex("inner", 64, [&sum](const size_t index) { sum += u32(index); });
    });
    CHECK(sum == 64 * (63 * 64 / 2), "%u", sum.load());
    TaskScheduler->ForEachIndex("empty", 0, [&sum](size_t) { sum = 0; });
    CHECK(sum != 0);
}

TEST(jobs, threads_that_are_no_workers_push_and_wait)
{
    std::atomic<u32> done{};
    std::vector<std::thread> threads;
    for (u32 thread = 0; thread < 4; ++thread)
    {
        threads.emplace_back([&done] {
            CHECK(TaskManager::GetCurrentWorkerID() == size_t(-1));
            for (u32 i = 0; i < 1000; ++i)
                TaskScheduler->Wait(TaskScheduler->AddTask("test", [&done] { ++done; }));
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    CHECK(done == 4000, "%u", done.load());
}

TEST(jobs, a_handle_never_comes_to_mean_another_task)
{
    CHECK(TaskScheduler->IsFinished({}));
    TaskScheduler->Wait({});

    const TaskHandle first = TaskScheduler->AddTask("first", [] {});
    TaskScheduler->Wait(first);
    std::atomic<bool> open{};
    const TaskHandle held = TaskScheduler->AddJob(JobPriority::High, "held", [&open] {
        while (!open)
            std::this_thread::yield();
    });

    // Every slot is used again many times over.
    std::atomic<u32> done{};
    u32 seen_unfinished = 0;
    for (u32 round = 0; round < 1000; ++round)
    {
        const TaskHandle all = TaskScheduler->AddTask("all", [&done](const TaskHandle self) {
            for (u32 i = 0; i < 100; ++i)
                TaskScheduler->AddTask("one", self, [&done] { ++done; });
        });
        seen_unfinished += !TaskScheduler->IsFinished(first);
        TaskScheduler->Wait(all);
        TaskScheduler->Wait(TaskScheduler->AddJob(JobPriority::High, "job", [&done] { ++done; }));
        seen_unfinished += !TaskScheduler->IsFinished(first);
    }
    CHECK(!seen_unfinished, "%u times", seen_unfinished);
    CHECK(done == 101000, "%u", done.load());
    CHECK(!TaskScheduler->IsFinished(held));
    TaskScheduler->Wait(first);
    open = true;
    TaskScheduler->Wait(held);
    CHECK(TaskScheduler->IsFinished(held));
}

TEST(jobs, a_task_begins_after_what_it_follows)
{
    tests::Random random;
    constexpr u32 COUNT = 600;
    for (u32 round = 0; round < 50; ++round)
    {
        std::vector<std::atomic<bool>> done(COUNT);
        std::vector<TaskHandle> tasks(COUNT);
        std::atomic<u32> early{};
        for (u32 i = 0; i < COUNT; ++i)
        {
            u32 first[After::MOST]{};
            After after;
            const u32 follows = i ? random.below(After::MOST + 1) : 0;
            for (u32 k = 0; k < follows; ++k)
            {
                first[k] = i - 1 - random.below(std::min(i, 40u));
                after.tasks[k] = tasks[first[k]];
            }
            const auto work = [&done, &early, first, follows, i] {
                for (u32 k = 0; k < follows; ++k)
                    early += !done[first[k]];
                done[i] = true;
            };
            tasks[i] = random.below(2) ? TaskScheduler->AddTask("task", after, work) :
                                         TaskScheduler->AddJob(JobPriority(random.below(2)), "job", after, work);
        }
        for (u32 i = COUNT; i--;)
            TaskScheduler->Wait(tasks[i]);
        CHECK(!early, "%u in round %u", early.load(), round);
        CHECK(std::ranges::all_of(done, [](const std::atomic<bool>& it) { return it.load(); }));
    }
}

TEST(jobs, a_task_that_follows_another_waits_for_its_parts)
{
    for (u32 round = 0; round < 1000; ++round)
    {
        std::atomic<u32> parts{};
        u32 seen = 0;
        const TaskHandle whole = TaskScheduler->AddTask("whole", [&parts](const TaskHandle self) {
            for (u32 i = 0; i < 6; ++i)
                TaskScheduler->AddTask("part", self, [&parts] { ++parts; });
        });
        TaskScheduler->Wait(TaskScheduler->AddTask("after", After{whole}, [&] { seen = parts; }));
        CHECK(seen == 6, "%u in round %u", seen, round);
    }
}

// Whoever waits does the work it waits for and nothing else: a long task of somebody else never lands on it.
TEST(jobs, a_wait_runs_only_what_belongs_to_it)
{
    const std::thread::id here = std::this_thread::get_id();
    for (u32 round = 0; round < 200; ++round)
    {
        std::atomic<bool> open{}, foreign_here{};
        std::atomic<u32> done{};
        const auto foreign_work = [&, here] {
            if (std::this_thread::get_id() == here)
                foreign_here = true;
            comes_true([&open] { return open.load(); });
        };
        const TaskHandle below = TaskScheduler->AddTask("foreign", foreign_work);
        const TaskHandle own = TaskScheduler->AddTask("own", [&done](const TaskHandle self) {
            for (u32 i = 0; i < 4; ++i)
                TaskScheduler->AddTask("part", self, [&done] {
                    TaskScheduler->ForEachIndex("loop", 8, [&done](size_t) { ++done; });
                });
        });
        const TaskHandle above = TaskScheduler->AddTask("foreign", foreign_work);
        TaskScheduler->Wait(own);
        CHECK(done == 32, "%u", done.load());
        CHECK(!foreign_here, "round %u", round);
        open = true;
        TaskScheduler->Wait(below);
        TaskScheduler->Wait(above);
    }
}

TEST(jobs, jobs_begin_by_their_priority_and_then_in_order)
{
    std::string order;
    std::vector<TaskHandle> jobs;
    HeldBackground held(*TaskScheduler);
    for (const JobPriority priority : { JobPriority::Low, JobPriority::Normal, JobPriority::High })
    {
        for (char i = 0; i < 3; ++i)
        {
            const char name = char("adg"[size_t(priority)] + i);
            jobs.push_back(TaskScheduler->AddJob(priority, "ordered", [&order, name] { order += name; }));
        }
    }
    held.let_go(1);
    for (const TaskHandle job : jobs)
        CHECK(ended(*TaskScheduler, job));
    CHECK(order == "abcdefghi", "%s", order.c_str());
}

TEST(jobs, jobs_that_follow_one_another_are_a_queue)
{
    tests::Random random;
    u32 done = 0, wrong = 0;
    TaskHandle last;
    for (u32 i = 0; i < 5000; ++i)
    {
        last = TaskScheduler->AddJob(JobPriority(random.below(3)), "queue", After{last}, [&done, &wrong, i] {
            wrong += done != i;
            ++done;
        });
    }
    TaskScheduler->Wait(last);
    CHECK(done == 5000 && !wrong, "%u done, %u out of turn", done, wrong);
}

TEST(jobs, a_job_somebody_waits_for_is_never_behind_the_others)
{
    std::atomic<bool> open{};
    std::vector<TaskHandle> long_ones;
    for (u32 i = 0; i < 100; ++i)
    {
        long_ones.push_back(TaskScheduler->AddJob(JobPriority::Normal, "long", [&open] {
            while (!open)
                std::this_thread::yield();
        }));
    }
    CHECK(ended(*TaskScheduler, TaskScheduler->AddJob(JobPriority::High, "wanted", [] {})));
    open = true;
    for (const TaskHandle job : long_ones)
        TaskScheduler->Wait(job);
}

TEST(jobs, in_play_the_background_keeps_to_its_part)
{
    const size_t most = std::max<size_t>(TaskScheduler->GetWorkersCount() / 4, 2);
    std::atomic<size_t> at_work{}, seen{};
    const auto work = [&at_work, &seen] {
        const size_t now = ++at_work;
        for (size_t before = seen; before < now && !seen.compare_exchange_weak(before, now);)
            ;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        --at_work;
    };
    TaskScheduler->SetInPlay(true);
    std::vector<TaskHandle> jobs;
    for (u32 i = 0; i < 64; ++i)
        jobs.push_back(TaskScheduler->AddJob(i % 2 ? JobPriority::Normal : JobPriority::Low, "in play", work));
    for (const TaskHandle job : jobs)
        CHECK(ended(*TaskScheduler, job));
    TaskScheduler->SetInPlay(false);
    CHECK(seen <= most, "%zu at once, %zu are allowed", seen.load(), most);
}

TEST(jobs, what_is_in_no_hurry_leaves_a_place_in_play)
{
    const size_t most = std::max<size_t>(TaskScheduler->GetWorkersCount() / 4, 2);
    std::atomic<bool> open{};
    std::atomic<size_t> begun{};
    TaskScheduler->SetInPlay(true);
    std::vector<TaskHandle> slow;
    for (size_t i = 0; i < most; ++i)
    {
        slow.push_back(TaskScheduler->AddJob(JobPriority::Low, "slow", [&open, &begun] {
            ++begun;
            while (!open)
                std::this_thread::yield();
        }));
    }
    CHECK(comes_true([&] { return begun == most - 1; }));
    CHECK(ended(*TaskScheduler, TaskScheduler->AddJob(JobPriority::Normal, "normal", [] {})));
    CHECK(begun == most - 1, "%zu of %zu places", begun.load(), most);
    open = true;
    for (const TaskHandle job : slow)
        CHECK(ended(*TaskScheduler, job));
    TaskScheduler->SetInPlay(false);
}

TEST(jobs, a_loop_of_a_job_stays_in_the_background)
{
    for (const JobPriority priority : { JobPriority::High, JobPriority::Normal, JobPriority::Low })
    {
        std::vector<std::atomic<u32>> hits(20000);
        std::atomic<u32> in_frame{};
        const TaskHandle job = TaskScheduler->AddJob(priority, "job", [&] {
            xr_parallel_for("loop", TaskRange<size_t>(0, hits.size(), 7), [&](const TaskRange<size_t>& range) {
                in_frame += TaskManager::GetCurrentWorkerID() < TaskScheduler->GetWorkersCount();
                for (size_t i = range.begin(); i != range.end(); ++i)
                    ++hits[i];
            });
        });
        CHECK(ended(*TaskScheduler, job));
        CHECK(!in_frame, "%u parts", in_frame.load());
        CHECK(std::ranges::all_of(hits, [](const std::atomic<u32>& it) { return it == 1; }));
    }
}

// What is kept once for a thread is found by its number.
TEST(jobs, no_two_threads_have_one_number)
{
    std::mutex lock;
    std::map<size_t, std::thread::id> owners;
    u32 wrong = 0;
    const auto look = [&](size_t) {
        const size_t id = TaskManager::GetCurrentWorkerID();
        const std::lock_guard guard(lock);
        wrong += id >= TaskScheduler->GetThreadsCount() ||
            owners.try_emplace(id, std::this_thread::get_id()).first->second != std::this_thread::get_id();
    };
    CHECK(TaskManager::GetCurrentWorkerID() == 0);
    TaskScheduler->ForEachIndex("frame", 5000, look);
    CHECK(ended(*TaskScheduler, TaskScheduler->AddJob(JobPriority::High, "background", [&look] {
        TaskScheduler->ForEachIndex("background", 5000, look);
    })));
    CHECK(!wrong, "%u looks", wrong);
}

TEST(jobs, a_scheduler_that_stops_finishes_all_but_the_least)
{
    // The thread that makes a scheduler is its primary one: this has a thread to itself.
    std::thread([] {
        TaskManager own;
        const auto held = std::make_shared<u32>();
        std::atomic<bool> normal{}, low{}, after_low{};
        TaskHandle dropped;
        std::thread opener;
        {
            std::atomic<size_t> at_work{};
            std::atomic<bool> open{};
            const size_t threads = own.GetThreadsCount() - own.GetWorkersCount();
            for (size_t i = 0; i < threads; ++i)
            {
                own.AddJob(JobPriority::High, "held", [&] {
                    ++at_work;
                    while (!open)
                        std::this_thread::yield();
                });
            }
            CHECK(comes_true([&] { return at_work == threads; }));
            dropped = own.AddJob(JobPriority::Low, "low", [&low, held] { low = true; });
            own.AddJob(JobPriority::Low, "after it", After{dropped}, [&after_low, held] { after_low = true; });
            own.AddJob(JobPriority::Normal, "normal", [&normal] { normal = true; });
            opener = std::thread([&] {
                ended(own, dropped);
                open = true;
            });
            own.Stop();
            opener.join();
        }
        CHECK(normal && !low && !after_low);
        CHECK(held.use_count() == 1, "%ld", held.use_count());

        u32 late = 0;
        CHECK(own.IsFinished(own.AddJob(JobPriority::High, "late", [&late] { ++late; })));
        CHECK(own.IsFinished(own.AddJob(JobPriority::Low, "late", [&late] { ++late; })));
        own.Wait(own.AddTask("late", [&late] { ++late; }));
        own.ForEachIndex("late", 10, [&late](size_t) { ++late; });
        CHECK(late == 12, "%u", late);

        // A service that still sends a job to itself under the lock the job takes does not stand still.
        std::mutex of_service;
        {
            const std::lock_guard guard(of_service);
            CHECK(own.IsFinished(own.AddServiceJob(JobPriority::High, "late", [&late, &of_service] {
                const std::lock_guard again(of_service);
                ++late;
            })));
        }
        CHECK(late == 12, "%u", late);
    }).join();
}

// How long a job somebody waits for takes to begin, and a loop of the frame to end, with the background idle and with every
// place in it taken by jobs that go on. What it gives way to is not to tell the difference.
TEST(jobs_bench, beside_long_jobs)
{
    constexpr u32 ROUNDS = 400;
    const auto median = [](std::vector<double>& times) {
        std::ranges::nth_element(times, times.begin() + times.size() / 2);
        return times[times.size() / 2];
    };
    for (const bool in_play : {false, true})
    {
        TaskScheduler->SetInPlay(in_play);
        for (const bool busy : {false, true})
        {
            std::atomic<bool> enough{};
            std::vector<TaskHandle> fillers;
            for (size_t i = 0; busy && i < TaskScheduler->GetWorkersCount(); ++i)
            {
                fillers.push_back(TaskScheduler->AddJob(JobPriority::Normal, "filler", [&enough] {
                    while (!enough)
                        _mm_pause();
                }));
            }
            std::vector<double> begins, loops;
            for (u32 round = 0; round < ROUNDS; ++round)
            {
                std::atomic<double> after{-1.};
                const tests::Stopwatch watch;
                const TaskHandle job = TaskScheduler->AddJob(JobPriority::High, "wanted", [&] { after = watch.ms(); });
                ended(*TaskScheduler, job);
                begins.push_back(after);

                const tests::Stopwatch frame;
                TaskScheduler->ForEachIndex("frame", 256, [](size_t) {
                    for (u32 i = 0; i < 500; ++i)
                        _mm_pause();
                });
                loops.push_back(frame.ms());
            }
            enough = true;
            for (const TaskHandle job : fillers)
                TaskScheduler->Wait(job);
            const double slowest = std::ranges::max(begins);
            printf("    %s, %s: a wanted job begins after %.3f ms (at worst %.3f), a loop of the frame takes %.3f ms\n",
                in_play ? "in play" : "loading", busy ? "beside long jobs" : "alone", median(begins), slowest, median(loops));
        }
    }
    TaskScheduler->SetInPlay(false);
}

// What it costs to give work away, without the work.
TEST(jobs, more_than_the_background_holds_are_done_all_the_same)
{
    std::atomic<u32> done{};
    TaskHandle last;
    constexpr u32 COUNT = 100000;
    for (u32 i = 0; i < COUNT; ++i)
        last = TaskScheduler->AddJob(JobPriority::Normal, "one of many", After{last}, [&done] { ++done; });
    TaskScheduler->Wait(last);
    CHECK(done == COUNT, "%u", done.load());
}

TEST(jobs_bench, empty_work)
{
    constexpr u32 COUNT = 200000;
    const auto of_one = [](const tests::Stopwatch& watch) { return watch.ms() * 1e6 / COUNT; };
    {
        const tests::Stopwatch watch;
        for (u32 i = 0; i < COUNT; ++i)
            TaskScheduler->Wait(TaskScheduler->AddTask("empty", [] {}));
        printf("    a task, added and waited for: %.0f ns\n", of_one(watch));
    }
    {
        TaskHandle last;
        const tests::Stopwatch watch;
        for (u32 i = 0; i < COUNT; ++i)
            last = TaskScheduler->AddJob(JobPriority::Normal, "empty", After{last}, [] {});
        TaskScheduler->Wait(last);
        printf("    a job of a queue: %.0f ns\n", of_one(watch));
    }
    {
        const tests::Stopwatch watch;
        for (u32 i = 0; i < COUNT / 100; ++i)
            TaskScheduler->ForEachIndex("empty", 256, [](size_t) {});
        printf("    a loop of 256 indices: %.0f ns\n", of_one(watch) * 100);
    }
}
