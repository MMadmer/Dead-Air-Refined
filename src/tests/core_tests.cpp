// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The tasks and the containers of xrCore: loops within loops, waiting threads, and vectors and maps of a fixed size against their
// edges.

#include "xrCore/xrCore.h"
#include "xrCore/Containers/FixedMap.h"
#include "xrCore/FixedVector.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/buffer_vector.h"

#include "check.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <span>
#include <thread>
#include <vector>

TEST(core, task_manager_runs_every_index_once)
{
    xr_vector<std::atomic<u32>> hits(100000);
    TaskScheduler->ForEachIndex(hits.size(), [&](size_t i) { ++hits[i]; });
    u32 wrong = 0;
    for (const auto& h : hits)
        wrong += h != 1;
    CHECK(!wrong, "%u of %zu", wrong, hits.size());
}

TEST(core, a_task_ends_after_all_it_was_given)
{
    for (u32 round = 0; round < 2000; ++round)
    {
        std::atomic<u32> done{};
        Task& parent = TaskScheduler->AddTask([&done](Task& self) {
            for (u32 i = 0; i < 8; ++i)
            {
                TaskScheduler->AddTask(self, [&done](Task& child) {
                    TaskScheduler->AddTask(child, [&done] { ++done; });
                    ++done;
                });
            }
        });
        TaskScheduler->Wait(parent);
        CHECK(parent.IsFinished());
        CHECK(done == 16, "%u in round %u", done.load(), round);
    }
}

TEST(core, loops_run_within_loops)
{
    std::atomic<u32> sum{};
    TaskScheduler->ForEachIndex(64, [&sum](size_t) {
        TaskScheduler->ForEachIndex(64, [&sum](const size_t index) { sum += u32(index); });
    });
    CHECK(sum == 64 * (63 * 64 / 2), "%u", sum.load());
    TaskScheduler->ForEachIndex(0, [&sum](size_t) { sum = 0; });
    CHECK(sum != 0);
}

TEST(core, threads_that_are_no_workers_push_and_wait)
{
    std::atomic<u32> done{};
    std::vector<std::thread> threads;
    for (u32 thread = 0; thread < 4; ++thread)
    {
        threads.emplace_back([&done] {
            CHECK(TaskManager::GetCurrentWorkerID() == size_t(-1));
            for (u32 i = 0; i < 1000; ++i)
                TaskScheduler->Wait(TaskScheduler->AddTask([&done] { ++done; }));
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    CHECK(done == 4000, "%u", done.load());
}

namespace
{
// Counts its living, so that a container that forgets or doubles one is seen.
struct Counted
{
    static inline s32 alive{};
    s32 value{};

    Counted() { ++alive; }
    explicit Counted(const s32 value) : value(value) { ++alive; }
    Counted(const Counted& other) : value(other.value) { ++alive; }
    Counted& operator=(const Counted&) = default;
    ~Counted() { --alive; }
};
} // namespace

TEST(core, a_vector_in_a_borrowed_buffer_keeps_its_elements)
{
    {
        alignas(Counted) std::byte place[32 * sizeof(Counted)];
        buffer_vector<Counted> numbers(place, 32);
        std::vector<s32> expected;
        RandomStream random(3);
        const auto same = [&] {
            return std::ranges::equal(numbers, expected, {}, &Counted::value) && Counted::alive == s32(expected.size());
        };
        for (s32 step = 0; step < 5000; ++step)
        {
            const s32 at = random.randI(0, s32(expected.size()) + 1);
            switch (expected.size() > 28 ? 2 : expected.empty() ? 0 : random.randI(4))
            {
            case 0:
                numbers.push_back(Counted(step));
                expected.push_back(step);
                break;
            case 1:
                numbers.insert(numbers.begin() + at, 3, Counted(step));
                expected.insert(expected.begin() + at, 3, step);
                break;
            case 2:
                numbers.erase(numbers.begin() + at / 2, numbers.begin() + at);
                expected.erase(expected.begin() + at / 2, expected.begin() + at);
                break;
            default:
                numbers.pop_back();
                expected.pop_back();
            }
            CHECK(same(), "after step %d", step);
        }
    }
    CHECK(Counted::alive == 0, "%d are left", Counted::alive);
}

TEST(core, a_fixed_map_gives_its_values_in_order)
{
    xr_fixed_map<u32, u32> map;
    RandomStream random(5);
    std::map<u32, u32> expected;
    for (u32 pass = 0; pass < 3; ++pass)
    {
        map.clear();
        expected.clear();
        for (u32 i = 0; i < 1000; ++i)
        {
            const u32 key = u32(random.randI(700));
            map.insert(key)->second = i;
            expected[key] = i;
        }
        xr_vector<u32> values;
        map.get_left_right(values);
        CHECK(std::ranges::equal(values, expected | std::views::values), "pass %u", pass);
        values.clear();
        map.get_right_left(values);
        CHECK(std::ranges::equal(values, expected | std::views::values | std::views::reverse), "pass %u", pass);
    }
}

TEST(core, a_short_vector_loses_the_element_it_is_told_to)
{
    svector<u32, 8> numbers;
    for (u32 i = 0; i < 8; ++i)
        numbers.push_back(i);
    numbers.erase(0u);
    numbers.erase(numbers.begin() + 3);
    numbers.erase(numbers.size() - 1);
    const u32 left[] = {1, 2, 3, 5, 6};
    CHECK(std::ranges::equal(numbers, left));
    u32 put = 9;
    numbers.insert(1, put);
    const u32 more[] = {1, 9, 2, 3, 5, 6};
    CHECK(std::ranges::equal(numbers, more));
}

TEST(core, a_short_vector_leaves_out_what_does_not_fit)
{
    struct
    {
        svector<u32, 4> numbers;
        u32 behind{7};
    } place;
    svector<u32, 4>& numbers = place.numbers;
    const u32 many[] = {1, 2, 3, 4, 5, 6};
    for (const u32 number : many)
        numbers.push_back(number);
    CHECK(std::ranges::equal(numbers, std::span(many, 4)));
    u32 put = 9;
    numbers.insert(1, put);
    CHECK(std::ranges::equal(numbers, std::span(many, 4)));
    numbers.assign(many + 1, 5);
    CHECK(std::ranges::equal(numbers, std::span(many + 1, 4)));
    numbers.resize(100);
    CHECK(numbers.size() == 4);
    numbers.pop_back();
    numbers.insert(3, put);
    CHECK(numbers.back() == 9);
    CHECK(place.behind == 7);
}

TEST(core, a_fixed_map_gives_back_all_it_made)
{
    {
        xr_fixed_map<u32, Counted> map;
        for (u32 key = 0; key < 100; ++key)
            map.insert(key * 37 % 101)->second.value = s32(key);
        CHECK(map.size() == 100);
    }
    CHECK(Counted::alive == 0, "%d are left", Counted::alive);
}
