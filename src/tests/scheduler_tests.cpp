// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The turns of the objects (xrEngine/xrSheduler.h): the periods the configs ask for, who goes first, what happens when there is
// more to do than a frame has.

#include "xrCore/xrCore.h"

#include "xrEngine/ISheduled.h"
#include "xrEngine/ObjectTurns.h"
#include "xrEngine/xrSheduler.h"

#include "check.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <thread>

namespace
{
constexpr u64 microsecond = 1000;
constexpr u64 millisecond = 1000 * microsecond;

u64 test_time; // of the schedulers under test: only turns take any

u64 test_clock() { return test_time; }

struct Thinker final : ISheduled
{
    SchedulerData data;
    float scale{};
    u64 cost{};
    bool needed{true};
    std::function<void()> act;

    u32 turns{};
    u32 last_dt{};
    u32 longest_dt{};

    SchedulerData& GetSchedulerData() override { return data; }
    float shedule_Scale() const override { return scale; }
    bool shedule_Needed() override { return needed; }

    void shedule_Update(const u32 dt) override
    {
        ++turns;
        last_dt = dt;
        longest_dt = std::max(longest_dt, dt);
        test_time += cost;
        if (act)
            act();
    }

    void forget() { turns = last_dt = longest_dt = 0; }
};

xr_vector<Thinker> thinkers_of(const size_t count, const u32 t_min, const u64 cost)
{
    xr_vector<Thinker> thinkers(count);
    for (Thinker& thinker : thinkers)
    {
        thinker.data.t_min = t_min;
        thinker.cost = cost;
    }
    return thinkers;
}

// Runs updates 16 ms apart and tells how long the longest of them was.
u64 run_frames(CSheduler& scheduler, u32& now, const u32 frames)
{
    u64 longest = 0;
    for (u32 frame = 0; frame < frames; ++frame)
    {
        const u64 start = test_time;
        scheduler.Update(now += 16, false);
        longest = std::max(longest, test_time - start);
    }
    return longest;
}
} // namespace

TEST(scheduler, periods_are_those_the_configs_ask_for)
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    const struct
    {
        u32 t_min, t_max;
        float scale;
        u32 period;
    } cases[]{
        {100, 250, 0.f, 100}, {100, 250, 0.5f, 362}, {100, 250, 1.f, 625}, {100, 250, 7.f, 625}, {100, 250, -1.f, 100},
        {100, 250, nan, 100}, {20, 1000, 0.f, 30}, {20, 1000, 0.1f, 127}, {20, 50, 1.f, 525}, {1, 1, 0.5f, 265},
        {1000, 1000, 0.3f, 1000}, {5000, 5000, 0.5f, 5000}, {100, 2500, 1.f, 1750}, {20000, 60000, 1.f, 30500},
    };
    for (const auto& it : cases)
    {
        SchedulerData data;
        data.t_min = it.t_min;
        data.t_max = it.t_max;
        CHECK(data.Period(it.scale) == it.period, "%u..%u at %f: %u", it.t_min, it.t_max, it.scale, data.Period(it.scale));
    }
}

TEST(scheduler, real_time_goes_first_and_every_frame)
{
    CSheduler scheduler(&test_clock);
    Thinker other, actor;
    xr_string told;
    other.act = [&] { told += 'o'; };
    actor.act = [&] { told += 'a'; };
    scheduler.Register(&other);
    scheduler.Register(&actor, true);

    scheduler.Update(1000, false);
    CHECK(told == "a" && actor.last_dt == 0, "%s", told.c_str());
    scheduler.Update(1016, false);
    CHECK(told == "aao" && actor.last_dt == 16 && other.last_dt == 16, "%s", told.c_str());
    scheduler.Update(1032, false);
    CHECK(told == "aaoa", "%s", told.c_str());

    actor.needed = false;
    scheduler.Update(1048, false);
    actor.needed = true;
    told.clear();
    scheduler.Update(1064, false);
    CHECK(told.front() == 'a' && actor.last_dt == 16);
}

TEST(scheduler, what_is_due_together_goes_in_the_order_of_registration)
{
    CSheduler scheduler(&test_clock);
    xr_vector<Thinker> thinkers(40);
    xr_vector<size_t> order, expected;
    for (size_t i = 0; i < thinkers.size(); ++i)
        thinkers[i].act = [&, i] { order.push_back(i); };

    for (Thinker& thinker : thinkers)
        scheduler.Register(&thinker);
    // the slots of these are given again, from the last one to the first
    for (const size_t i : {3, 17, 30})
        scheduler.Unregister(&thinkers[i]);
    for (const size_t i : {17, 3, 30})
        scheduler.Register(&thinkers[i]);
    for (size_t i = 0; i < thinkers.size(); ++i)
        if (i != 3 && i != 17 && i != 30)
            expected.push_back(i);
    expected.insert(expected.end(), {17, 3, 30});

    scheduler.Update(1000, false);
    scheduler.Update(1016, false);
    CHECK(order == expected);
}

TEST(scheduler, an_object_without_need_leaves)
{
    CSheduler scheduler(&test_clock);
    Thinker thinker;
    scheduler.Register(&thinker);
    thinker.needed = false;
    u32 now = 1000;
    run_frames(scheduler, now, 3);
    CHECK(!thinker.turns && !scheduler.Registered(&thinker));
    scheduler.Unregister(&thinker);

    thinker.needed = true;
    scheduler.Register(&thinker);
    CHECK(scheduler.Registered(&thinker));
    run_frames(scheduler, now, 2);
    CHECK(thinker.turns == 1);
}

// Turns that register and unregister themselves and each other at random, against the plain truth.
TEST(scheduler, a_turn_may_register_and_unregister_anybody)
{
    CSheduler scheduler(&test_clock);
    tests::Random random{7};
    constexpr unsigned count = 96;
    xr_vector<Thinker> thinkers(count);
    bool registered[count]{}, realtime[count]{};
    u32 since[count]{}; // the time of the last turn or of the registration
    u32 now = 1000;

    const auto change = [&](const unsigned i)
    {
        if (registered[i])
            scheduler.Unregister(&thinkers[i]);
        else
            scheduler.Register(&thinkers[i], realtime[i] = random.below(8) == 0);
        registered[i] = !registered[i];
        since[i] = now;
    };
    for (unsigned i = 0; i < count; ++i)
    {
        thinkers[i].cost = random.below(200) * microsecond;
        thinkers[i].act = [&, i]
        {
            CHECK(registered[i], "a turn of an object that has left");
            CHECK(thinkers[i].turns == 1, "two turns in one update");
            since[i] = now;
            if (random.below(3) == 0)
                change(i);
            if (random.below(3) == 0)
                change(random.below(count));
        };
    }

    for (u32 update = 0; update < 20000; ++update)
    {
        now += 1 + random.below(30);
        for (Thinker& thinker : thinkers)
            thinker.forget();
        for (unsigned changes = random.below(3); changes; --changes)
            change(random.below(count));
        scheduler.Update(now, random.below(50) == 0);
        for (unsigned i = 0; i < count; ++i)
        {
            CHECK(scheduler.Registered(&thinkers[i]) == registered[i]);
            CHECK(!registered[i] || now - since[i] < 150, "a turn is %u ms late", now - since[i]);
        }
    }
}

TEST(scheduler, second_turns_are_spread_over_the_period)
{
    CSheduler scheduler(&test_clock);
    xr_vector<Thinker> thinkers = thinkers_of(100, 160, 0);
    u32 now = 1000, turns = 0;
    for (Thinker& thinker : thinkers)
    {
        thinker.act = [&] { ++turns; };
        scheduler.Register(&thinker);
    }
    run_frames(scheduler, now, 2);
    CHECK(turns == 100);
    for (u32 frame = 0; frame < 10; ++frame)
    {
        turns = 0;
        run_frames(scheduler, now, 1);
        CHECK(turns >= 8 && turns <= 12, "frame %u: %u turns", frame, turns);
    }
}

// Forty people of 0.4 ms a turn, ten turns a second: 2.6 ms a frame.
TEST(scheduler, a_common_load_keeps_its_periods_and_its_allowance)
{
    CSheduler scheduler(&test_clock);
    xr_vector<Thinker> thinkers = thinkers_of(40, 100, 400 * microsecond);
    for (Thinker& thinker : thinkers)
        scheduler.Register(&thinker);
    u32 now = 1000;
    const u64 first = run_frames(scheduler, now, 10);
    CHECK(first <= g_object_turns->allowance_most + 400 * microsecond, "%.2f ms", double(first) / millisecond);

    run_frames(scheduler, now, 100);
    for (Thinker& thinker : thinkers)
        thinker.forget();
    const u64 longest = run_frames(scheduler, now, 1000);
    CHECK(longest <= 4500 * microsecond, "%.2f ms", double(longest) / millisecond);
    for (const Thinker& thinker : thinkers)
    {
        // 112 ms is the first frame after the period
        CHECK(thinker.turns >= 16000 / 128, "%u turns", thinker.turns);
        CHECK(thinker.longest_dt <= 176, "%u ms", thinker.longest_dt);
    }
}

// Twice as much as a frame may give: the periods grow, all of them alike, and the frame does not.
TEST(scheduler, too_much_makes_the_periods_longer_and_not_the_frames)
{
    CSheduler scheduler(&test_clock);
    xr_vector<Thinker> thinkers = thinkers_of(300, 100, 400 * microsecond);
    for (Thinker& thinker : thinkers)
        scheduler.Register(&thinker);
    u32 now = 1000;
    run_frames(scheduler, now, 100);
    for (Thinker& thinker : thinkers)
        thinker.forget();
    const u64 longest = run_frames(scheduler, now, 1000);
    CHECK(longest <= g_object_turns->allowance_most + 400 * microsecond, "%.2f ms", double(longest) / millisecond);

    const auto [least, most] = std::ranges::minmax(thinkers, {}, &Thinker::turns);
    CHECK(least.turns * 10 >= most.turns * 9, "%u and %u turns", least.turns, most.turns);
}

TEST(scheduler, a_turn_larger_than_the_allowance_does_not_wait_for_ever)
{
    CSheduler scheduler(&test_clock);
    xr_vector<Thinker> cheap = thinkers_of(400, 20, 5 * microsecond);
    xr_vector<Thinker> heavy = thinkers_of(3, 200, 6 * millisecond);
    for (xr_vector<Thinker>* const thinkers : {&cheap, &heavy})
        for (Thinker& thinker : *thinkers)
            scheduler.Register(&thinker);
    u32 now = 1000;
    run_frames(scheduler, now, 100);
    for (Thinker& thinker : heavy)
        thinker.forget();
    const u64 longest = run_frames(scheduler, now, 1000);
    CHECK(longest < 12 * millisecond, "two in one frame: %.2f ms", double(longest) / millisecond);
    for (const Thinker& thinker : heavy)
        CHECK(thinker.turns >= 16000 / 240, "%u turns", thinker.turns);
}

TEST(scheduler, without_a_limit_everybody_has_his_turn)
{
    CSheduler scheduler(&test_clock);
    xr_vector<Thinker> thinkers = thinkers_of(200, 100, millisecond);
    for (Thinker& thinker : thinkers)
        scheduler.Register(&thinker);
    scheduler.Update(1000, true);
    scheduler.Update(1016, true);
    CHECK(std::ranges::all_of(thinkers, [](const Thinker& thinker) { return thinker.turns == 1; }));
}

TEST(scheduler, any_thread_registers)
{
    CSheduler scheduler(&test_clock);
    constexpr size_t each = 2000;
    xr_vector<Thinker> thinkers(4 * each);
    xr_vector<std::thread> threads;
    for (size_t first = 0; first < 4; ++first)
        threads.emplace_back([&, first]
        {
            for (size_t i = first; i < thinkers.size(); i += 4)
                scheduler.Register(&thinkers[i]);
            for (size_t i = first; i < thinkers.size(); i += 8)
                scheduler.Unregister(&thinkers[i]);
        });
    for (std::thread& thread : threads)
        thread.join();

    scheduler.Update(1000, true);
    scheduler.Update(1016, true);
    for (size_t i = 0; i < thinkers.size(); ++i)
        CHECK(thinkers[i].turns == (i % 8 < 4 ? 0u : 1u));
}

// What the scheduler itself costs: a level's objects whose turns do nothing.
TEST(scheduler_bench, two_thousand_objects)
{
    CSheduler scheduler;
    tests::Random random;
    xr_vector<Thinker> thinkers(2000);
    for (Thinker& thinker : thinkers)
    {
        thinker.scale = random(0.f, 1.f);
        scheduler.Register(&thinker);
    }
    u32 now = 1000;
    constexpr u32 frames = 20000;
    const tests::Stopwatch watch;
    for (u32 frame = 0; frame < frames; ++frame)
        scheduler.Update(now += 16, false);
    const double ms = watch.ms();
    u64 turns = 0;
    for (const Thinker& thinker : thinkers)
        turns += thinker.turns;
    printf("%.2f us a frame, %.0f ns a turn, %.0f turns a frame\n", ms * 1000. / frames, ms * 1'000'000. / double(turns),
        double(turns) / frames);
}
