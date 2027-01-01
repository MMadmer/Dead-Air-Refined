// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The late start of a frame (Deferred/LateStart.h): input read after the wait is younger, and no frame is lost by it. And how
// fast presents come beside the display (Core/present_pacing.h), which says how many of them may be queued.

#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Core/present_pacing.h"
#include "Layers/Vulkan/Deferred/LateStart.h"

#include "check.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace
{
using xray::render::LateStart;

struct Pace
{
    double period; // of a frame, ms
    double age;    // of the input as the card begins with the frame, ms
    bool late;
};

// A main thread that simulates and draws, a thread that records what is drawn and may be one frame behind, and a card
// that begins a frame 1 ms after all of it is recorded. The main thread never draws while the card has more than one
// frame left. `holds`: the engine's own low latency mode. `shown`: a present holds the recording thread until so long
// after the card is done with the frame before it, ms.
Pace play(const float simulate, const float draw, const float record, const float card, const float jitter, const bool by_rule,
    const bool holds = false, const float shown = -1.f)
{
    constexpr int Frames = 2000, Settled = 200;
    tests::Random random{7};
    LateStart rule;
    double done[2]{}, recorded = 0, now = 0, began = 0, age = 0;
    for (int i = 0; i < Frames; ++i)
    {
        if (i == Settled)
            began = done[1];
        if (by_rule && rule.on())
        {
            const bool waits = now < done[0];
            now = std::max(now, done[0]) + (waits && holds ? rule.hold() : 0.);
        }
        const double input = now;
        const float simulated = simulate + random(0.f, jitter);
        const double drawing = std::max(now + simulated, done[0]);
        const double drawn = drawing + draw;
        now = std::max(drawn, recorded);
        const double free = std::max(recorded, shown < 0.f ? 0. : done[0] + shown);
        recorded = std::max(std::max(drawing, free) + record, drawn);
        const double tail = std::max(recorded - std::max(free - drawing, 0.) - drawn, 0.);
        const double begins = std::max(recorded + 1.0, done[1]);
        if (i >= Settled)
            age += begins - input;
        done[0] = std::exchange(done[1], begins + card);
        rule.frame(simulated + draw, float(tail), card);
    }
    return {(done[1] - began) / (Frames - Settled), age / (Frames - Settled), rule.on()};
}
} // namespace

TEST(pace, an_input_read_after_the_wait_is_younger_and_costs_no_frames)
{
    for (const float card : {6.f, 9.f, 12.f, 16.f, 25.f})
    {
        for (const float work : {0.3f, 0.6f, 0.8f, 0.95f, 1.2f, 2.f})
        {
            for (const float recording : {0.5f, 1.f, 2.f})
            {
                for (const float jitter : {0.f, 1.f, 3.f})
                {
                    const float simulate = card * work * 0.4f, draw = card * work * 0.6f, record = draw * recording;
                    const Pace before = play(simulate, draw, record, card, jitter, false);
                    const Pace after = play(simulate, draw, record, card, jitter, true);
                    CHECK(after.period <= before.period * 1.005, "card %.0f, work %.2f, recording %.1f, jitter %.0f: %.3f ms after %.3f ms",
                        card, work, recording, jitter, after.period, before.period);
                    CHECK(after.age <= before.age + 0.01, "card %.0f, work %.2f, recording %.1f, jitter %.0f: %.3f ms old after %.3f ms",
                        card, work, recording, jitter, after.age, before.age);
                    if (after.late)
                        CHECK(after.age < before.age - 1.0, "card %.0f, work %.2f, recording %.1f, jitter %.0f: %.3f ms old after %.3f ms",
                            card, work, recording, jitter, after.age, before.age);
                }
            }
        }
    }
    CHECK(play(4.f, 5.f, 5.f, 14.f, 1.f, true).late);
    CHECK(!play(4.f, 5.f, 9.f, 14.f, 1.f, true).late);
    CHECK(!play(5.f, 6.f, 6.f, 12.f, 1.f, true).late);
}

TEST(pace, a_frame_held_until_the_card_is_about_to_be_done_is_younger_still_and_costs_no_frames)
{
    for (const float card : {9.f, 12.f, 16.f, 25.f, 40.f})
    {
        for (const float work : {0.2f, 0.4f, 0.6f, 0.9f, 1.3f})
        {
            for (const float jitter : {0.f, 1.f, 3.f})
            {
                const float simulate = card * work * 0.4f, draw = card * work * 0.6f, record = draw;
                const Pace late = play(simulate, draw, record, card, jitter, true);
                const Pace held = play(simulate, draw, record, card, jitter, true, true);
                CHECK(held.period <= late.period * 1.005, "card %.0f, work %.1f, jitter %.0f: %.3f ms after %.3f ms", card, work, jitter,
                    held.period, late.period);
                CHECK(held.age <= late.age + 0.01, "card %.0f, work %.1f, jitter %.0f: %.3f ms old after %.3f ms", card, work, jitter,
                    held.age, late.age);
            }
        }
    }
    // A card that needs 25 ms for what takes 10 to hand over: the input waited a whole frame of it, and waits no more.
    CHECK(play(4.f, 6.f, 6.f, 25.f, 1.f, true).age > 24.);
    CHECK(play(4.f, 6.f, 6.f, 25.f, 1.f, true, true).age < 17.);
}

TEST(pace, a_recording_thread_held_by_the_present_is_no_busy_one)
{
    for (const float card : {12.f, 17.f, 25.f})
    {
        for (const float work : {0.3f, 0.5f, 0.7f, 1.f})
        {
            for (const float shown : {0.f, 0.2f, 0.4f})
            {
                const float simulate = card * work * 0.4f, draw = card * work * 0.6f, record = draw * 0.5f;
                const Pace before = play(simulate, draw, record, card, 1.f, false, false, card * shown);
                const Pace after = play(simulate, draw, record, card, 1.f, true, false, card * shown);
                CHECK(after.period <= before.period * 1.005, "card %.0f, work %.1f, shown %.1f: %.3f ms after %.3f ms", card, work, shown,
                    after.period, before.period);
                CHECK(after.age <= before.age + 0.01, "card %.0f, work %.1f, shown %.1f: %.3f ms old after %.3f ms", card, work, shown,
                    after.age, before.age);
            }
        }
    }
    // As measured beside generated frames: 9 ms of the main thread, 2.5 ms of recording that starts 6 ms after the wait ends.
    CHECK(play(5.f, 4.f, 2.5f, 17.f, 0.5f, true, false, 6.f).late);
}

TEST(pace, a_long_frame_brings_the_wait_back_to_the_middle_for_a_while)
{
    LateStart rule;
    CHECK(!rule.on());
    for (int i = 0; i < 100; ++i)
        rule.frame(6.f, 0.f, 12.f);
    CHECK(rule.on());
    rule.frame(30.f, 0.f, 12.f);
    CHECK(!rule.on());
    for (int i = 0; i < 20; ++i)
        rule.frame(6.f, 0.f, 12.f);
    CHECK(!rule.on());
    for (int i = 0; i < 200; ++i)
        rule.frame(6.f, 0.f, 12.f);
    CHECK(rule.on());

    // what lies between the two thresholds changes nothing
    for (int i = 0; i < 400; ++i)
        rule.frame(10.f, 0.f, 12.f);
    CHECK(rule.on());
    rule.reset();
    for (int i = 0; i < 400; ++i)
        rule.frame(10.f, 0.f, 12.f);
    CHECK(!rule.on());
}

namespace
{
// A clock that is told of presents that come every `interval` milliseconds.
struct Presents
{
    xrpacing::PresentClock clock;
    std::chrono::steady_clock::time_point now{};

    bool slower(const double interval, const double refresh_rate, const int count = 100)
    {
        for (int i = 0; i < count; ++i)
        {
            now += std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double, std::milli>(interval));
            clock.Tick(now, refresh_rate);
        }
        return clock.Slower();
    }
};
} // namespace

TEST(pace, presents_are_slower_than_the_display_only_past_its_refresh)
{
    Presents presents;
    CHECK(!presents.slower(1000. / 60., 60.));
    CHECK(presents.slower(20., 60.));
    // between the two thresholds everything stays as it is
    CHECK(presents.slower(17.4, 60.));
    CHECK(!presents.slower(1000. / 60., 60.));
    CHECK(!presents.slower(17.4, 60.));
    // the window went to a faster display
    CHECK(presents.slower(17.4, 144.));
}

TEST(pace, a_pause_and_an_unknown_display_are_no_slow_presents)
{
    Presents presents;
    CHECK(!presents.slower(10., 60.));
    CHECK(!presents.slower(2000., 60., 3));
    CHECK(!presents.slower(200., 0.));
    CHECK(presents.slower(200., 60.));
    presents.clock.Reset();
    CHECK(!presents.clock.Slower());
    CHECK(!presents.slower(200., 60., 1), "one present has no rate");
}
