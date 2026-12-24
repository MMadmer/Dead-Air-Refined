// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Scratch memory: lists that grow, scopes within scopes, blocks that come and go, and a thread lent out inside a scope.
#include "xrCore/xrCore.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/TaskManager.hpp"

#include "check.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iterator>
#include <thread>
#include <vector>

namespace
{
// How many items are not what `count_up` put there.
u32 strangers(const ScratchVector<u32>& list, const u32 from)
{
    u32 count = 0;
    for (size_t i = 0; i < list.size(); ++i)
        count += list[i] != from + u32(i);
    return count;
}

void count_up(ScratchVector<u32>& list, const u32 from, const u32 count)
{
    for (u32 i = 0; i < count; ++i)
        list.push_back(from + u32(list.size()));
}
} // namespace

TEST(scratch, lists_of_a_scope_grow_side_by_side)
{
    const ScratchScope scratch;
    ScratchVector<u32> first(scratch), second(scratch);
    CHECK(first.empty() && first.begin() == first.end());
    for (u32 round = 0; round < 1000; ++round)
    {
        count_up(first, 0, 1);
        count_up(second, 7000, 3);
    }
    CHECK(first.size() == 1000 && second.size() == 3000);
    CHECK(!strangers(first, 0) && !strangers(second, 7000));

    second.pop_back();
    CHECK(second.back() == 7000 + 2998);
    second.clear();
    second.resize(5000);
    CHECK(second.size() == 5000 && std::all_of(second.begin(), second.end(), [](const u32 item) { return !item; }));
    CHECK(!strangers(first, 0));
}

TEST(scratch, a_list_takes_the_items_of_another)
{
    const ScratchScope scratch;
    ScratchVector<u32> list(scratch), other(scratch);
    list.append_range(std::vector<u32>{});
    CHECK(list.empty());
    count_up(list, 0, 3);
    count_up(other, 3, 1); // so that the list cannot grow where it lies
    std::vector<u32> more(500);
    std::ranges::generate(more, [next = 3u]() mutable { return next++; });
    list.append_range(more);
    CHECK(list.size() == 503 && !strangers(list, 0));
    other.append_range(list);
    CHECK(other.size() == 504 && std::equal(list.begin(), list.end(), other.begin() + 1));
}

TEST(scratch, an_item_of_the_list_itself_is_added_while_it_moves)
{
    const ScratchScope scratch;
    ScratchVector<u32> list(scratch, 1), other(scratch);
    count_up(list, 5, 1);
    while (list.size() < 5000)
    {
        other.push_back(0); // so that the list cannot grow where it lies
        list.push_back(list[0]);
    }
    CHECK(std::count(list.begin(), list.end(), 5u) == std::ptrdiff_t(list.size()));
}

TEST(scratch, a_scope_gives_back_what_it_took)
{
    const ScratchScope scratch;
    std::byte* const before = static_cast<std::byte*>(scratch.take(64, 64));
    ScratchVector<u32> kept(scratch);
    count_up(kept, 1, 100);
    std::byte* const top = static_cast<std::byte*>(scratch.take(64, 64));
    for (const u32 count : {10u, 1000u, 100000u, 1000000u, 10u})
    {
        const ScratchScope inner;
        ScratchVector<u32> list(inner);
        count_up(list, count, count);
        CHECK(list.size() == count && !strangers(list, count));
    }
    CHECK(before < top);
    CHECK(static_cast<std::byte*>(scratch.take(64, 64)) == top + 64, "the room after the inner scopes is the room before them");
    CHECK(!strangers(kept, 1));
}

TEST(scratch, a_closed_scope_leaves_its_block_to_the_next)
{
    const auto place = [] {
        const ScratchScope scratch;
        return scratch.take(1, 1);
    };
    const void* const first = place();
    CHECK(place() == first && place() == first);
    {
        const ScratchScope scratch;
        const ScratchVector<u32> large(scratch, 4000000);
        CHECK(large.capacity() >= 4000000 && large.empty());
    }
    const void* const second = place();
    CHECK(place() == second);
}

TEST(scratch, room_is_aligned_as_asked)
{
    struct alignas(32) Wide
    {
        float values[8];
    };
    const ScratchScope scratch;
    for (const size_t alignment : {size_t(1), size_t(2), size_t(4), size_t(8), size_t(16), size_t(32), ScratchScope::ALIGNMENT})
    {
        (void)scratch.take(1, 1);
        CHECK(!(reinterpret_cast<uintptr_t>(scratch.take(3, alignment)) % alignment), "%zu", alignment);
    }
    ScratchVector<Wide> wide(scratch);
    for (u32 i = 0; i < 20000; ++i)
        wide.push_back({{float(i)}});
    CHECK(!(reinterpret_cast<uintptr_t>(wide.data()) % alignof(Wide)));
    CHECK(wide[0].values[0] == 0.f && wide.back().values[0] == 19999.f);
}

TEST(scratch, threads_have_memory_of_their_own)
{
    std::atomic<u32> wrong{};
    std::vector<std::thread> threads;
    for (u32 id = 0; id < 4; ++id)
    {
        threads.emplace_back([&wrong, id] {
            for (u32 round = 0; round < 50; ++round)
            {
                const ScratchScope scratch;
                ScratchVector<u32> list(scratch);
                count_up(list, id * 1000000, 20000);
                wrong += strangers(list, id * 1000000);
            }
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    CHECK(!wrong, "%u", wrong.load());
}

TEST(scratch, a_waiting_thread_works_above_its_scope)
{
    std::atomic<u32> wrong{};
    const auto work = [&wrong](const u32 from, const u32 count, const auto& within) {
        const ScratchScope scratch;
        ScratchVector<u32> list(scratch);
        count_up(list, from, count);
        within();
        count_up(list, from, count);
        wrong += strangers(list, from) + (list.size() != count * 2);
    };
    for (u32 round = 0; round < 50; ++round)
    {
        TaskScheduler->ForEachIndex("outer", 16, [&work](const size_t outer) {
            work(u32(outer) * 1000, 500, [&work, outer] {
                TaskScheduler->ForEachIndex("inner", 16, [&work, outer](const size_t inner) {
                    work(u32(outer * 16 + inner) * 100, 3000, [] {});
                });
            });
        });
    }
    CHECK(!wrong, "%u", wrong.load());
}
