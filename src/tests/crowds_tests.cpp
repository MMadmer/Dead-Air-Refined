// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Crowds: particles that stay and go on at levels of their own.
#include "effects_stage.h"

#include "xrEffects/Play/Inspect.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

using namespace tests::of_effects;

namespace
{
constexpr std::string_view rats = R"(
effect rats {
    lod = 0
    emitter rats {
        most = 200000   ages = false   interpolate = false
        levels = (15, 40, 100)   ticks = (1, 2, 4, 8)
        emitter.update { spawn_burst(count = user.count) }
        agent.spawn {
            place_in_box(size = (user.size, 0, user.size))
            agent.radius = 0.3
            agent.home = agent.position
            agent.frights = 0
            agent.fear = 0
        }
        agent.update { wander(speed = 1.5) go() }
        stage aside (pairs = 1.5, levels = 3) { give_way() }
        signal frightened { agent.frights += 1 agent.fear = signal.power agent.position = signal.place + (0, 1, 0) }
        sprites { }
    }
    user.count = 100
    user.size = 40.0
}
effect counted {
    emitter all {
        ages = false   motion = none   most = 5000   interpolate = false
        emitter.update { spawn_burst(count = 3000) }
        particle.spawn { place_in_box(size = (20, 6, 20)) agent.met = 0 }
        particle.update { agent.met = 0 }
        stage near (pairs = 1.25) { agent.met += 1 }
        sprites { }
    }
}
)";

Handle play(Stage_of& stage, const float count, const float size)
{
    const Handle handle = stage.player.play("rats", {});
    stage.player.set(handle, "count", {&count, 1});
    stage.player.set(handle, "size", {&size, 1});
    return handle;
}

double milliseconds(const auto& work)
{
    const auto from = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
}
} // namespace

// Those near a page are found in the cells about it: the same ones as when everybody is asked.
TEST(crowds, neighbours)
{
    Stage_of stage(rats);
    const Handle handle = stage.player.play("counted", {});
    stage.run(0.05f);
    const u32 all = stage.player.emitter_of(handle, "all");
    std::vector<Fvector> places;
    std::vector<float> met;
    Inspector(stage.player).rows(handle, all, {"particle.position", "particle.met"}, [&](const std::span<const float> row) {
        places.push_back({row[0], row[1], row[2]});
        met.push_back(row[3]);
    });
    CHECK(places.size() == 3000);
    u32 wrong = 0;
    for (size_t i = 0; i < places.size(); ++i)
    {
        u32 near = 0;
        for (size_t k = 0; k < places.size(); ++k)
            near += k != i && places[i].distance_to_sqr(places[k]) < 1.25f * 1.25f;
        if (float(near) != met[i] && !wrong++)
            printf("    %u near (%f, %f, %f), %f met\n", near, places[i].x, places[i].y, places[i].z, met[i]);
    }
    CHECK(!wrong, "%u of them", wrong);
}

// Far ones go on seldom, and yet nobody loses any time.
TEST(crowds, levels)
{
    Stage_of stage(rats);
    const Handle handle = play(stage, 6000, 300);
    const u32 emitter = stage.player.emitter_of(handle, "rats");
    CHECK(emitter == 0 && stage.player.emitter_of(handle, "mice") == no_slot);
    stage.run(4);
    CHECK(stage.player.particles_of(handle) == 6000, "%u", stage.player.particles_of(handle));
    const Inspector inspector(stage.player);
    std::array<u32, 4> at{};
    std::set<u32> ids;
    float longest = 0;
    inspector.rows(handle, emitter, {"particle.position", "particle.id", "particle.behind", "particle.velocity"}, [&](const std::span<const float> row) {
        const float distance = std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
        ++at[distance < 15 ? 0 : distance < 40 ? 1 : distance < 100 ? 2 : 3];
        ids.insert(u32(row[3]));
        longest = std::max(longest, row[4]);
        CHECK(std::isfinite(row[5]) && std::abs(row[5]) < 5);
    });
    CHECK(ids.size() == 6000 && at[0] && at[3]);
    CHECK(longest > 0.05f && longest < 0.14f, "%f", longest);
    // Those who are near one another share a page.
    const float spread = inspector.page_size(handle, emitter);
    CHECK(spread < 90, "%f metres", spread);
    const auto views = inspector.instances("rats");
    CHECK(views.size() == 1 && views[0].emitters[0].levels[0] > 0 && views[0].emitters[0].levels[3] > 1000);
}

// A signal is heard once by those it reaches, at whatever level they are.
TEST(crowds, signals)
{
    Stage_of stage(rats);
    const Handle handle = play(stage, 2000, 200);
    stage.run(1);
    const std::vector<u32> near = stage.player.agents_near(handle, 0, {80, 0, 0}, 12);
    CHECK(near.size() > 2 && near.size() < 200, "%zu", near.size());
    if (near.empty())
        return;
    CHECK(!stage.player.call(handle, 0, "delighted", {}, 0, 1));
    CHECK(stage.player.call(handle, 0, "frightened", {80, 0, 0}, 12, 0.75f) == near.size());
    stage.run(1.f / 60);
    const std::set<u32> called(near.begin(), near.end());
    u32 frightened = 0, wrong = 0;
    const auto count = [&] {
        frightened = wrong = 0;
        Inspector(stage.player).rows(handle, 0, {"particle.id", "particle.frights", "particle.fear"}, [&](const std::span<const float> row) {
            frightened += row[1] == 1;
            wrong += row[1] != (called.contains(u32(row[0])) ? 1 : 0) || (row[1] == 1 && row[2] != 0.75f);
        });
    };
    count();
    CHECK(frightened == near.size() && !wrong, "%u, %u wrong", frightened, wrong);
    stage.run(0.5f);
    count();
    CHECK(!wrong);

    const Agent one{handle, 0, near[0]};
    CHECK(stage.player.call(one, "frightened", {1, 2, 3}, 1));
    stage.run(1.f / 60);
    CHECK(stage.player.get(one, "frights") == std::optional(std::array<float, 4>{2}));
}

// A bullet reaches the first of them that stands by its way, and nobody else.
TEST(crowds, call_along)
{
    Stage_of stage(rats);
    const Handle handle = play(stage, 2000, 40);
    stage.run(1);
    const auto places = [&] {
        std::vector<std::pair<u32, Fvector>> all;
        Inspector(stage.player).rows(handle, 0, {"particle.id", "particle.position"}, [&](const std::span<const float> row) {
            all.emplace_back(u32(row[0]), Fvector{row[1], row[2], row[3]});
        });
        return all;
    };
    constexpr float radius = 0.2f;
    u32 wrong = 0, met = 0;
    for (u32 shot = 0; shot < 60; ++shot)
    {
        const float turn = float(shot) * 0.7f, aside = float(shot % 7) * 3 - 9;
        const Fvector way{std::cos(turn), 0, std::sin(turn)}, from{-way.x * 25 - way.z * aside, 0, -way.z * 25 + way.x * aside};
        const Fvector to = Fvector().mad(from, way, shot % 3 ? 50.f : 12.f);
        // The same by asking everybody.
        u32 first = no_slot;
        float nearest = 1e9f;
        for (const auto& [id, place] : places())
        {
            const float along = std::clamp(Fvector(place).sub(from).dotproduct(way), 0.f, from.distance_to(to));
            if (along < nearest && Fvector().mad(from, way, along).distance_to(place) <= radius)
                nearest = along, first = id;
        }
        const u32 answered = stage.player.call_along(handle, 0, "frightened", from, to, radius, 1);
        wrong += answered != first;
        met += first != no_slot;
    }
    CHECK(!wrong && met > 20, "%u of 60 wrong, %u met somebody", wrong, met);

    const Handle others = play(stage, 50, 5);
    stage.run(0.5f);
    CHECK(stage.player.call_along(others, 0, "frightened", {-9, 0, 40}, {9, 0, 40}, radius, 1) == no_slot);
    CHECK(stage.player.call_along(others, 0, "no_such_signal", {-9, 0, 0}, {9, 0, 0}, 5, 1) == no_slot);
    const u32 one = stage.player.call_along(others, 0, "frightened", {-9, 0, 0}, {9, 0, 0}, 5, 1);
    CHECK(one != no_slot);
    stage.run(0.1f);
    u32 frightened = 0;
    Inspector(stage.player).rows(others, 0, {"particle.id", "particle.frights"}, [&](const std::span<const float> row) {
        frightened += row[1] > 0;
        wrong += row[1] > 0 && u32(row[0]) != one;
    });
    CHECK(frightened == 1 && !wrong, "%u answered", frightened);
}

// The game reads, writes and takes away one of them by its number.
TEST(crowds, agents)
{
    Stage_of stage(rats);
    const Handle handle = play(stage, 500, 40);
    stage.run(0.5f);
    const Agent one{handle, 0, 123};
    const std::array<float, 3> place{7, 0, 9};
    CHECK(stage.player.set(one, "position", place) && !stage.player.set(one, "position", std::span(place).first(2)) && !stage.player.set(one, "colour", place));
    const auto now = stage.player.get(one, "position");
    CHECK(now && (*now)[0] == 7 && (*now)[2] == 9);
    CHECK(stage.player.agents_near(handle, 0, {7, 0, 9}, 0.01f) == std::vector<u32>{123});
    CHECK(stage.player.remove(one) && !stage.player.remove(one) && !stage.player.get(one, "position"));
    CHECK(stage.player.particles_of(handle) == 499);
    stage.run(0.2f);
    CHECK(stage.player.particles_of(handle) == 499 && stage.player.get({handle, 0, 499}, "particle.position"));
}

// What the game asks for has to have a value from the birth on.
TEST(crowds, values_at_birth)
{
    const auto said = [](const std::string& text) {
        std::vector<Problem> problems;
        compiled(text, problems);
        return problems.empty() ? std::string() : problems[0].text;
    };
    CHECK(said("effect a { emitter e { interpolate = false emitter.update { spawn_burst() } agent.update { agent.mood = random() } sprites { } } }").contains("no value at the birth"));
    CHECK(said("effect a { emitter e { emitter.update { spawn_burst() } particle.update { if random() < 0.5 { particle.mood = 1 } } sprites { } } }")
              .contains("given to some only"));
    CHECK(said("effect a { emitter e { emitter.update { spawn_burst() } agent.spawn { agent.mood = 0 } agent.update { if random() < 0.5 { agent.mood = 1 } } sprites { } } }").empty());
}

// A crowd born all at once is put in order before it looks for its neighbours.
TEST(crowds, speed)
{
    Stage_of stage(rats);
    const Handle handle = play(stage, 100000, 632);
    const double first = milliseconds([&] { stage.run(1.f / 60); });
    stage.run(2);
    const double spent = milliseconds([&] { stage.run(2); }) / 120;
    Show show;
    const Viewer viewer;
    const double shown = milliseconds([&] {
        for (u32 i = 0; i < 20; ++i)
            show.make(stage.player, viewer);
    }) / 20;
    printf("    %u of a crowd: %.3f ms a frame, the first one %.3f ms, %.3f ms to show them\n", stage.player.particles_of(handle), spent, first, shown);
    CHECK(first < 500);
}
