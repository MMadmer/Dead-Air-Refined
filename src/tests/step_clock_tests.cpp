// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The feet heard by the time of their clips: once a step, at any rate and any frame, over the seam of a loop and from one
// clip to the next.
#include "xrCore/xrCore.h"

#include "player/step_clock.h"

#include "check.h"

#include <array>

namespace
{
constexpr StepClock::Moment steps[] = {{0.2f, 1.f, 0}, {0.65f, 1.f, 1}};
constexpr float turn = 1.f;

struct Heard
{
    std::array<u32, StepClock::most_legs> times{};
    xr_vector<u32> order;

    void listen(StepClock& clock, const u32 time)
    {
        clock.tell(time, [this](const u32 leg, float) {
            ++times[leg];
            order.push_back(leg);
        });
    }
};

struct Walker
{
    StepClock clock;
    Heard heard;
    float at{};
    u32 time{1000};

    void begin(const float from)
    {
        at = from;
        clock.begin(steps, turn, turn, at, 1.f, time);
    }

    void walk(const float seconds, const u32 frame, const float rate = 1.f)
    {
        for (float gone = 0.f; gone < seconds; gone += float(frame) * 0.001f)
        {
            time += frame;
            at += float(frame) * 0.001f * rate;
            if (at > turn)
                at -= turn;
            clock.pass(at, rate, time);
            heard.listen(clock, time);
        }
    }
};
} // namespace

TEST(step_clock, every_step_is_heard_once)
{
    // 144, 60 and 15 frames a second, at the ends of what a rate may be.
    for (const u32 frame : {7u, 16u, 66u})
    {
        for (const float rate : {0.85f, 1.f, 1.2f})
        {
            Walker walker;
            walker.begin(0.f);
            walker.walk(10.f, frame, rate);
            for (u32 leg = 0; leg < 2; ++leg)
                CHECK(walker.heard.times[leg] >= u32(10.f * rate) - 1 && walker.heard.times[leg] <= u32(10.f * rate) + 1);
            for (size_t i = 1; i < walker.heard.order.size(); ++i)
                CHECK(walker.heard.order[i] != walker.heard.order[i - 1]);
        }
    }
}

TEST(step_clock, a_change_of_clip_neither_doubles_nor_loses_a_step)
{
    // In the middle of a step he passes to another gait of the same phase, a little before or behind the moment.
    for (const float off : {-0.08f, 0.f, 0.08f})
    {
        for (float when = 0.f; when < 1.f; when += 0.05f)
        {
            Walker walker;
            walker.begin(0.f);
            walker.walk(3.f + when, 16);
            float there = walker.at + off;
            there -= std::floor(there / turn) * turn;
            walker.begin(there);
            walker.walk(3.f, 16);
            const xr_vector<u32>& order = walker.heard.order;
            for (size_t i = 1; i < order.size(); ++i)
                CHECK(order[i] != order[i - 1]);
            CHECK(order.size() >= 11 && order.size() <= 14);
        }
    }
}

TEST(step_clock, what_the_old_clip_came_to_is_told)
{
    StepClock clock;
    Heard heard;
    clock.begin(steps, turn, turn, 0.1f, 1.f, 1000);
    // The clip is changed in the frame in which its foot has come down.
    clock.pass(0.21f, 1.f, 1110);
    clock.begin({}, 0.f, 0.f, 0.f, 1.f, 1110);
    heard.listen(clock, 1110);
    CHECK(heard.times[0] == 1 && !heard.times[1]);

    clock.begin(steps, turn, turn, 0.1f, 1.f, 1120);
    clock.pass(0.3f, 1.f, 1320);
    clock.clear();
    heard.listen(clock, 1320);
    CHECK(heard.times[0] == 1);
}

TEST(step_clock, a_leap_of_the_time_is_no_step)
{
    StepClock clock;
    Heard heard;
    clock.begin(steps, turn, turn, 0.f, 1.f, 1000);
    clock.pass(0.6f, 1.f, 1016); // somebody has set it
    clock.pass(0.59f, 1.f, 1032); // and back
    heard.listen(clock, 1032);
    CHECK(!heard.times[0] && !heard.times[1]);
    clock.pass(0.7f, 1.f, 1142);
    heard.listen(clock, 1142);
    CHECK(!heard.times[0] && heard.times[1] == 1);
}
