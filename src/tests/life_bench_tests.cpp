// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the life costs (docs/dead-air/LIFE.md, 3 and 17): an ordinary step, a choice, a published
// picture, a night and two months at once, in a world and in worlds 5 and 20 times as large. By name only:
//   GrizzlyTests life_bench
#include "xrCore/xrCore.h"

#include "life_worlds.h"

namespace
{
using namespace worlds;

struct Land
{
    u32 times;
    Size size;
};
constexpr Land lands[]{{1, {4, 3, 12}}, {5, {10, 6, 12}}, {20, {20, 12, 12}}};

struct Costs
{
    double mean = 0, most = 0; // milliseconds
};

// `rounds` times the same; the first one is not counted, for it fills the caches.
template <typename Function>
Costs costs_of(const u32 rounds, const Function& run)
{
    Costs costs;
    run();
    for (u32 i = 0; i < rounds; ++i)
    {
        const tests::Stopwatch watch;
        run();
        const double ms = watch.ms();
        costs.mean += ms / rounds;
        costs.most = std::max(costs.most, ms);
    }
    return costs;
}

// A leap of a world that stands where `state` does.
double leap(const Ground& ground, const State& state, const Time length, const u32 threads)
{
    Threads team(threads);
    World world(ground.rules, ground.map);
    if (!load(world, state, team))
        return 0;
    const tests::Stopwatch watch;
    world.step({}, world.now() + length, team);
    return watch.ms();
}

void measure(const Land& land)
{
    const u32 threads = all_threads();
    const Ground ground = ground_of(rows(), land.size);
    Threads team(threads);
    // Two days with a game that answers, so that everybody has something to do.
    Game game(ground, {.seed = 3}, team);
    game.live(2 * day);
    in_order(game.world, "after two days");
    const std::shared_ptr<const State> state = game.state;
    printf("  %2u times: %zu places, %u people, %zu companies, %u packs, %zu events\n", land.times,
        state->places.size(), living(*state), state->companies.size(), packs(*state), state->events.size());

    const Costs published = costs_of(50, [&game] { (void)game.world.publish(); });
    printf("    publish: %.3f ms, %.3f ms at most\n", published.mean, published.most);

    u32 asked = 0, goes = 0;
    const Costs chosen = costs_of(10, [&] {
        asked = goes = 0;
        ask(*state, *ground.rules, *ground.map, [&](const life::Life& life) {
            for (Index i = 0; i < state->companies.size(); ++i)
            {
                const Company& c = state->companies[i];
                if (c.way == Way::Gone || c.family != none8)
                    continue;
                ++asked;
                goes += life::choice::outing(life, i).goal != none;
            }
            return 0;
        });
    });
    printf("    choice: %.1f us each, %u of %u would go\n", 1000 * chosen.mean / std::max(asked, 1u), goes, asked);

    // A minute of the game is eighteen seconds of play: what one job of the game brings.
    for (const u32 count : {1u, threads})
    {
        Threads few(count);
        World world(ground.rules, ground.map);
        if (!load(world, *state, few))
            return;
        const Costs stepped = costs_of(12 * hour / minute, [&] { world.step({}, world.now() + minute, few); });
        printf("    step of a minute, %2u threads: %.3f ms, %.3f ms at most\n", count, stepped.mean, stepped.most);
    }
    for (const u32 count : {1u, threads})
        printf("    leap, %2u threads: 8 hours %.1f ms, 60 days %.0f ms\n", count,
            leap(ground, *state, 8 * hour, count), leap(ground, *state, 60 * day, count));
}
} // namespace

TEST(life_bench, one_world) { measure(lands[0]); }
TEST(life_bench, five_times) { measure(lands[1]); }
TEST(life_bench, twenty_times) { measure(lands[2]); }
