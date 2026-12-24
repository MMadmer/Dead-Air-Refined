// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The story of a slow frame (xrCore/Hitches.h): what it did, what it waited for, and only for a frame unlike the others.

#include "xrCore/xrCore.h"
#include "xrCore/Hitches.h"

#include "check.h"

#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace
{
// How long it was: a busy machine makes it longer than asked.
float work(double ms)
{
    const tests::Stopwatch watch;
    while (watch.ms() < ms)
        ;
    return float(watch.ms());
}

// The number after `what` in the line.
float told(const std::string& line, const std::string& what)
{
    const size_t at = line.find(what);
    CHECK(at != std::string::npos, "'%s' in '%s'", what.c_str(), line.c_str());
    return at == std::string::npos ? -1.f : float(std::atof(line.c_str() + at + what.size()));
}

// Frames of a millisecond, so that the usual one is known. Answers the longest: a busy machine makes some of them longer.
float quiet_frames(u32 count)
{
    float longest = 0.f;
    for (u32 i = 0; i < count; ++i)
    {
        const tests::Stopwatch watch;
        Hitches::frame_begins(i);
        work(1.);
        Hitches::frame_ends(true);
        longest = std::max(longest, float(watch.ms()));
    }
    return longest;
}
} // namespace

TEST(hitches, a_slow_frame_tells_what_it_did)
{
    Hitches::reset();
    Hitches::slower_than_ms = 25;
    const float longest = quiet_frames(5);

    float spawned, modelled, waited, alone;
    Hitches::frame_begins(77);
    {
        const Hitches::Scope spawn(Hitches::Work::Spawn, "wolf");
        spawned = work(4.);
        {
            const Hitches::Scope model(Hitches::Work::Model, "monsters\\wolf");
            const Hitches::Scope file(Hitches::Work::File, "monsters\\wolf.ogf");
            modelled = work(12.);
        }
        const Hitches::Wait wait(Hitches::For::Graphics);
        waited = work(8.);
    }
    {
        const Hitches::Scope file(Hitches::Work::File, "alone.ltx");
        alone = work(3.);
    }
    const float unnamed = work(5.);
    pcstr said = Hitches::frame_ends(true);
    CHECK(said);
    if (!said)
        return;

    const std::string line = said;
    CHECK(line.starts_with("frame 77 took "), "%s", line.c_str());
    CHECK_NEAR(told(line, "took "), spawned + modelled + waited + alone + unnamed, 2.f);
    const float usual = told(line, "usually ");
    CHECK(usual > .9f && usual < longest + .1f, "%s", line.c_str());
    CHECK_NEAR(told(line, "spawn wolf "), spawned, 1.5f, "without what lay within: %s", line.c_str());
    CHECK_NEAR(told(line, "model monsters\\wolf "), modelled, 1.5f);
    CHECK_NEAR(told(line, "file alone.ltx "), alone, 1.5f);
    CHECK(line.find("wolf.ogf") == std::string::npos, "a model's file is the model's time");
    CHECK_NEAR(told(line, "the graphics "), waited, 1.5f);
    CHECK_NEAR(told(line, "not named "), unnamed, 1.5f);
    CHECK(line.find("model") < line.find("spawn"), "the longest first");
}

TEST(hitches, only_a_frame_unlike_the_others_in_play_is_told)
{
    Hitches::reset();
    const auto frame = [](double ms, bool in_play) {
        Hitches::frame_begins(1);
        work(ms);
        return Hitches::frame_ends(in_play);
    };
    Hitches::slower_than_ms = 5;
    frame(1., false);
    CHECK(!frame(20., true), "the first in play is the end of a load");
    CHECK(!frame(12., true));
    for (u32 i = 0; i < 10; ++i)
        CHECK(!frame(12., true), "a slow machine is no hitch");
    CHECK(frame(60., true));
    CHECK(!frame(60., false));
    Hitches::slower_than_ms = 0;
    frame(1., true), frame(1., true);
    CHECK(!frame(20., true));
    Hitches::slower_than_ms = 25;
}

TEST(hitches, the_tasks_waited_for_are_named)
{
    Hitches::reset();
    quiet_frames(3);
    Hitches::frame_begins(5);
    float worked = 0.f, waited = 0.f;
    std::thread other([&worked] {
        const Hitches::Scope work_there(Hitches::Work::Pipeline, "a + b");
        worked = work(40.);
    });
    {
        const Hitches::Wait wait(Hitches::For::Tasks);
        const tests::Stopwatch watch;
        other.join();
        waited = float(watch.ms());
    }
    const pcstr said = Hitches::frame_ends(true);
    CHECK(said);
    const std::string line = said ? said : "";
    CHECK_NEAR(told(line, "tasks waited for "), waited, 1.5f);
    CHECK_NEAR(told(line, "other threads: pipeline a + b "), worked, 1.5f);
}

TEST(hitches, many_threads_write_and_the_ring_stays_readable)
{
    Hitches::reset();
    quiet_frames(3);
    const tests::Stopwatch watch;
    Hitches::frame_begins(9);
    std::vector<std::thread> threads;
    for (u32 thread = 0; thread < 8; ++thread)
        threads.emplace_back([] {
            for (u32 i = 0; i < 20000; ++i)
                const Hitches::Scope scope(Hitches::Work::Texture, "a_name_of_a_texture_that_is_a_good_deal_longer_than_a_slot_of_the_ring_can_hold\\end");
        });
    for (u32 i = 0; i < 50; ++i)
        Hitches::report();
    {
        const Hitches::Wait wait(Hitches::For::Tasks);
        for (std::thread& thread : threads)
            thread.join();
        work(30. + watch.ms() / 2.); // the others are named where a quarter of the frame was a wait
    }
    const Hitches::Scope last(Hitches::Work::Script, nullptr);
    const pcstr said = Hitches::frame_ends(true);
    CHECK(said && std::string(said).find("ring_can_hold\\end ") != std::string::npos, "%s", said ? said : "nothing");
}

TEST(hitches_bench, a_scope)
{
    const tests::Stopwatch watch;
    for (u32 i = 0; i < 1000000; ++i)
        const Hitches::Scope scope(Hitches::Work::Texture, "wpn\\wpn_ak74");
    printf("    a scope %.0f ns\n", watch.ms());
    const tests::Stopwatch waits;
    for (u32 i = 0; i < 1000000; ++i)
        const Hitches::Wait wait(Hitches::For::Tasks);
    printf("    a wait %.0f ns\n", waits.ms());
}
