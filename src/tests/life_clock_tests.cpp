// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The clock of the Zone (docs/dead-air/LIFE.md, 12): at the usual speed its age is the calendar
// the old conditions have always read, a stopped one holds, and whatever its speed becomes the age never jumps.
#include "xrCore/xrCore.h"

#include "life_worlds.h"

namespace
{
using namespace worlds;
using life::Clock;

constexpr s64 ms_of_day = s64(day) * 1000;

// What the base scripts make of the time and of the start they are given: whole days, and weeks of so many days.
s64 days_seen(const s64 now, const s64 start) { return (now - start) / 1000 / day; }
double weeks_seen(const s64 now, const s64 start, const s32 length) { return double(days_seen(now, start)) / length; }

struct Reader // of a clock, as a script: the time of the game, and the start as far back as the Zone is old
{
    const Clock& clock;

    [[nodiscard]] s64 now(const s64 calendar) const { return clock.start + calendar; }
    [[nodiscard]] s64 start(const s64 calendar) const { return now(calendar) - clock.age(calendar); }
};

s64 leap(tests::Random& random) // a frame, a night or a month
{
    const s64 most[]{40, 1000, s64(hour) * 1000, ms_of_day, 60 * ms_of_day};
    return 1 + s64(random.next()) * s64(random.below(1000)) % most[random.below(u32(std::size(most)))];
}
} // namespace

TEST(life_clock, as_intended_it_is_the_calendar)
{
    tests::Random random{3};
    for (const s64 start : {s64(0), s64(begins) * 1000, s64(63072000000123)})
    {
        const Clock clock{.start = start};
        const Reader seen{clock};
        s64 calendar = 0;
        for (u32 i = 0; i < 10000; ++i, calendar += leap(random))
        {
            CHECK(clock.age(calendar) == calendar && seen.start(calendar) == start, "at %lld ms",
                static_cast<long long>(calendar));
            const s64 now = seen.now(calendar);
            for (const s32 length : {7, 10, 1}) // of a week; a module has its own
                CHECK(weeks_seen(now, seen.start(calendar), length) == weeks_seen(now, start, length),
                    "weeks of %d days at %lld ms", length, static_cast<long long>(calendar));
        }
    }
}

TEST(life_clock, a_foreign_week_follows_the_age)
{
    // At half the speed whoever counts weeks of ten days comes to the third one on the fortieth day and not before.
    const Clock clock{.start = s64(begins) * 1000, .speed = whole / 2};
    const Reader seen{clock};
    for (s64 calendar = 0; calendar < 100 * ms_of_day; calendar += ms_of_day / 5)
    {
        const double weeks = weeks_seen(seen.now(calendar), seen.start(calendar), 10);
        CHECK((weeks >= 2) == (calendar >= 40 * ms_of_day), "%.1f weeks on day %.1f", weeks,
            double(calendar) / double(ms_of_day));
        CHECK(days_seen(seen.now(calendar), seen.start(calendar)) == calendar / 2 / ms_of_day);
    }
}

TEST(life_clock, stopped_it_holds_a_year)
{
    tests::Random random{5};
    Clock clock;
    clock.set_speed(21 * ms_of_day + 12345, 0);
    const s64 age = clock.age(21 * ms_of_day + 12345);
    CHECK(age == 21 * ms_of_day + 12345);
    for (s64 calendar = 21 * ms_of_day + 12345, end = 386 * ms_of_day; calendar < end; calendar += leap(random))
        CHECK(clock.age(calendar) == age, "on day %lld", static_cast<long long>(calendar / ms_of_day));
}

TEST(life_clock, no_change_of_speed_or_ceiling_jumps)
{
    tests::Random random{7};
    Clock clock;
    s64 calendar = 0, before = 0;
    double expected = 0; // in milliseconds, by the pieces between the changes
    for (u32 i = 0; i < 1000; ++i)
    {
        const s64 passed = 1 + random.below(u32(2 * ms_of_day));
        const s64 most = clock.ceiling ? std::max(s64(clock.ceiling) * ms_of_day, before) : s64(1) << 60;
        calendar += passed;
        expected = std::min(expected + double(passed) * clock.speed / whole, double(most));
        const s64 age = clock.age(calendar);
        CHECK(age >= before, "change %u: the Zone grew younger", i);
        CHECK_NEAR(age, expected, i + 2, "change %u", i);

        if (random.below(3))
            clock.set_speed(calendar, random.below(8) ? s32(random.below(4001)) : 0);
        else
            clock.set_ceiling(calendar, random.below(2) ? s32(random.below(1200)) : 0);
        CHECK(clock.age(calendar) == age, "change %u: from %lld to %lld ms", i, static_cast<long long>(age),
            static_cast<long long>(clock.age(calendar)));
        before = age;
    }
}

TEST(life_clock, a_ceiling_is_reached_and_lifted)
{
    Clock clock;
    clock.set_ceiling(0, 30);
    CHECK(clock.age(29 * ms_of_day) == 29 * ms_of_day);
    CHECK(clock.age(30 * ms_of_day) == 30 * ms_of_day && clock.age(200 * ms_of_day) == 30 * ms_of_day);
    clock.set_ceiling(200 * ms_of_day, 0);
    CHECK(clock.age(200 * ms_of_day) == 30 * ms_of_day, "lifting it is no leap");
    CHECK(clock.age(201 * ms_of_day) == 31 * ms_of_day, "it goes on from there");
    // One that lies below the present age holds what is; it makes nothing younger.
    clock.set_ceiling(201 * ms_of_day, 10);
    CHECK(clock.age(201 * ms_of_day) == 31 * ms_of_day && clock.age(300 * ms_of_day) == 31 * ms_of_day);
}

TEST(life_clock, an_age_that_is_added)
{
    Clock clock;
    clock.add(5 * ms_of_day, 10 * ms_of_day);
    CHECK(clock.age(5 * ms_of_day) == 15 * ms_of_day && clock.age(6 * ms_of_day) == 16 * ms_of_day);
    clock.add(6 * ms_of_day, -100 * ms_of_day);
    CHECK(clock.age(6 * ms_of_day) == 0, "nothing is younger than the first day");
    clock.set_speed(6 * ms_of_day, -5);
    CHECK(clock.speed == 0 && clock.age(100 * ms_of_day) == 0, "time does not run back");
}

// The same out of facts: a hundred changes of a world that lives.
TEST(life_clock, a_world_whose_speed_changes)
{
    life::Alone alone;
    const Ground made = ground_of(rows(), {.columns = 2, .rows = 2});
    World world(made.rules, made.map);
    world.compose({.seed = 4, .start = s64(begins) * 1000, .now = begins, .fresh = true}, made.census, alone);
    tests::Random random{11};
    Clock clock{.start = s64(begins) * 1000};
    for (u32 i = 0; i < 100; ++i)
    {
        const Time at = world.now() + random.below(6 * hour);
        const s64 calendar = s64(at - begins) * 1000;
        const s32 speed = s32(random.below(5)) * whole / 2, days = random.below(2) ? s32(random.below(40)) : 0;
        const fact::Any what = i % 3 ? fact::Any(fact::Speed{speed}) : fact::Any(fact::Ceiling{days});
        if (i % 3)
            clock.set_speed(calendar, speed);
        else
            clock.set_ceiling(calendar, days);
        const Fact told{at, what};
        world.step({&told, 1}, at + hour, alone);
        const std::shared_ptr<const State> state = world.publish();
        CHECK(life::read::calendar(*state, state->now) == s64(state->now - begins) * 1000, "the calendar is bent");
        CHECK(state->clock.age(calendar) == clock.age(calendar) && life::read::age(*state, *made.rules, none) ==
            s32(clock.age(calendar + s64(hour) * 1000) / day), "change %u", i);
    }
    xr_vector<Intent> said;
    world.take(said);
    CHECK(std::ranges::count_if(said, [](const Intent& one) {
        return std::holds_alternative<intent::AgeShown>(one.what); }) == 100, "whoever shows the age was not told");
}

// Stopped, no region is ever older than the world, whatever is done in it, and life goes on all the same.
TEST(life_clock, a_stopped_world_for_a_year)
{
    life::Alone alone;
    const Ground made = ground_of(rows(), {.columns = 2, .rows = 2});
    Game game(made, {.seed = 6, .speed = 0, .slice = 6 * hour}, alone);
    const s32 beasts = life::read::curve(*game.state, *made.rules, life::Curves::Beasts);
    Brought brought;
    game.live(365 * day, [&](const Game& now) {
        brought(now);
        CHECK(life::read::age(*now.state, *made.rules, none) == 0, "the Zone grew older");
        for (Index region = 0; region < made.map->regions.size(); ++region)
            CHECK(life::read::age(*now.state, *made.rules, region) <= 0, "region %u is older than the world", region);
    });
    CHECK(life::read::curve(*game.state, *made.rules, life::Curves::Beasts) == beasts);
    CHECK(brought.newcomers && brought.litters && brought.journeys, "%u people, %u packs, %u journeys",
        brought.newcomers, brought.litters, brought.journeys);
    in_order(game.world, "after a stopped year");
}
