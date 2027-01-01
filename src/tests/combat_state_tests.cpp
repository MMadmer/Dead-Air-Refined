// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The timeline of a state of an item in the hands, what a hud section says of it, and the presses kept for it.
#include "xrCore/xrCore.h"

#include "xrGame/base/combat/InputBuffer.h"
#include "xrGame/base/combat/StateTimeline.h"
#include "xrGame/item/hud_marks_def.h"

#include "check.h"

#include <string>

using combat::InputBuffer;
using combat::Moment;
using combat::StateTimeline;

namespace
{
constexpr u32 steps[] = {1, 16, 250, 5000};
constexpr u32 begin = 100000;

struct Played
{
    std::string moments;
    u32 end{};
    u32 act{};
};

// The state is played in frames of `step` milliseconds: what came, a letter each, and when it was over.
Played play(StateTimeline& timeline, u32 step)
{
    Played played;
    for (u32 now = begin + step; !played.end; now += step)
    {
        timeline.move_to(now);
        while (const auto moment = timeline.next())
        {
            played.moments += "AFZRS"[size_t(*moment)];
            if (*moment == Moment::Act)
                played.act = now - begin;
        }
        if (timeline.over())
            played.end = now - begin;
    }
    return played;
}

enum : u16
{
    fire = 1,
    aim,
    reload,
    more,
    last,
};
constexpr auto everything = [](u16) { return true; };
} // namespace

TEST(combat_state, every_moment_comes_once_and_in_order)
{
    for (const u32 step : steps)
    {
        StateTimeline timeline;
        timeline.start(begin, 2000);
        timeline.add(Moment::Sprint, 1500);
        timeline.add(Moment::Act, 900);
        timeline.add(Moment::Fire, 900);
        timeline.add(Moment::Aim, 0);
        const Played played = play(timeline, step);
        CHECK(played.moments == "ZAFS", "%u ms: %s", step, played.moments.c_str());
        // The state ends in the first frame past its length.
        CHECK(played.end == (2000 / step + 1) * step, "%u ms: %u", step, played.end);
        CHECK(played.act == (900 + step - 1) / step * step, "%u ms: %u", step, played.act);
    }
}

TEST(combat_state, an_act_nothing_names_comes_at_the_end)
{
    for (const u32 step : steps)
    {
        StateTimeline timeline;
        timeline.start(begin, 733);
        timeline.add(Moment::Fire, 600);
        CHECK(!timeline.act_named());
        const Played played = play(timeline, step);
        CHECK(played.moments == "FA", "%u ms: %s", step, played.moments.c_str());
        CHECK(played.act >= 733 && played.act <= played.end, "%u ms: %u", step, played.act);
    }
}

TEST(combat_state, every_named_act_comes_even_past_the_end)
{
    for (const u32 step : steps)
    {
        StateTimeline timeline;
        timeline.start(begin, 400);
        timeline.add(Moment::Act, 322);
        timeline.add(Moment::Act, 322);
        timeline.add(Moment::Act, 9000);
        CHECK(timeline.act_named());
        CHECK(play(timeline, step).moments == "AAA");
    }
}

TEST(combat_state, a_state_ended_early_still_acts)
{
    StateTimeline timeline;
    timeline.start(begin, 2000);
    timeline.add(Moment::Fire, 500);
    timeline.move_to(begin + 600);
    CHECK(timeline.next() == Moment::Fire && !timeline.next());
    CHECK(timeline.given(Moment::Fire) == 1 && !timeline.given(Moment::Act) && !timeline.over());
    CHECK(timeline.left() == 1400);
    timeline.finish();
    CHECK(timeline.next() == Moment::Act && !timeline.next());
    CHECK(timeline.over() && !timeline.left());
}

TEST(combat_state, nothing_happens_when_no_state_runs)
{
    StateTimeline timeline;
    timeline.add(Moment::Act, 10);
    timeline.move_to(begin);
    timeline.finish();
    CHECK(!timeline.next() && !timeline.over() && !timeline.running() && !timeline.left());

    timeline.start(begin, 100);
    for (u32 i = 0; i < 3 * StateTimeline::max_moments; ++i)
        timeline.add(Moment::Act, i);
    CHECK(play(timeline, 16).moments == std::string(StateTimeline::max_moments, 'A'));
    timeline.stop();
    CHECK(!timeline.next() && !timeline.running());
}

TEST(combat_state, the_words_name_the_moments)
{
    CHECK(combat::moment_named("act") == Moment::Act);
    CHECK(combat::moment_named("fire") == Moment::Fire);
    CHECK(combat::moment_named("aim") == Moment::Aim);
    CHECK(combat::moment_named("reload") == Moment::Reload);
    CHECK(combat::moment_named("sprint") == Moment::Sprint);
    CHECK(!combat::moment_named("Left") && !combat::moment_named(""));
}

TEST(combat_state, a_hud_section_says_the_moments_of_its_motions)
{
    std::string text = R"([test_hud]
anm_reload = test_reload
marks_reload = act 0.62, fire 0.8, sprint 1.5, nothing 0.1, act
marks_open = length 0.7
)";
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);
    const HudMarksDef def(ini, "Test_Hud");

    const HudMarks* reload = def.of("anm_reload");
    CHECK(reload && reload->marks.size() == 3 && reload->length == 0.f);
    if (reload && reload->marks.size() == 3)
    {
        CHECK(reload->marks[0].moment == Moment::Act && reload->marks[1].moment == Moment::Fire);
        CHECK_NEAR(reload->marks[0].part, 0.62f, 1e-6f);
        CHECK(reload->marks[2].moment == Moment::Sprint && reload->marks[2].part == 1.f);
    }
    const HudMarks* open = def.of("anm_open");
    CHECK(open && open->marks.empty());
    if (open)
        CHECK_NEAR(open->length, 0.7f, 1e-6f);
    CHECK(!def.of("anm_close"));
    CHECK(!HudMarksDef(ini, "no_such_hud").of("anm_reload") && !HudMarksDef(ini, {}).of("anm_reload"));
}

// Reload, and fire is pressed 50 ms before the end: the shot follows, whatever the length of a frame.
TEST(combat_state, a_press_before_the_end_is_given_after_it)
{
    for (const u32 step : steps)
    {
        StateTimeline timeline;
        InputBuffer buffer;
        timeline.start(begin, 2000);
        bool busy = true, pressed = false;
        u32 given = 0;
        for (u32 now = begin + step; now < begin + 20000; now += step)
        {
            if (!pressed && now - begin >= 1950)
            {
                buffer.press(fire, now);
                pressed = true;
            }
            timeline.move_to(now);
            const bool ended = timeline.over();
            if (ended)
            {
                buffer.wait(std::min(now, timeline.till()));
                timeline.stop();
            }
            if (!busy && buffer.take(everything))
                ++given;
            else if (!ended)
                buffer.wait(now);
            // The next state begins with the next frame.
            busy = timeline.running();
        }
        CHECK(given == 1, "%u ms: %u", step, given);
    }
}

TEST(combat_state, a_press_too_early_is_forgotten)
{
    InputBuffer buffer;
    buffer.press(fire, begin);
    buffer.wait(begin + combat::g_early_press->patience);
    CHECK(!buffer.empty());
    buffer.wait(begin + combat::g_early_press->patience + 1);
    CHECK(buffer.empty() && !buffer.take(everything));
}

TEST(combat_state, presses_are_given_by_time_and_once)
{
    InputBuffer buffer;
    buffer.press(aim, 1);
    buffer.press(fire, 2);
    buffer.press(aim, 3);
    CHECK(buffer.any([](u16 action) { return action == aim; }));
    CHECK(buffer.take(everything)->action == fire);
    CHECK(!buffer.take([](u16 action) { return action == fire; }));
    CHECK(buffer.take(everything)->action == aim);
    CHECK(buffer.empty());

    // The oldest gives way when there are too many.
    for (const u16 action : {fire, aim, reload, more, last})
        buffer.press(action, 10);
    CHECK(!buffer.any([](u16 action) { return action == fire; }));
    CHECK(buffer.take(everything)->action == aim);
    buffer.clear();
    CHECK(buffer.empty());
}

TEST(combat_state, a_tap_is_given_and_a_hold_that_never_began_is_not)
{
    InputBuffer buffer;
    buffer.press(fire, 1);
    buffer.press(aim, 1);
    buffer.release(aim, false);
    buffer.release(fire, true);
    const auto press = buffer.take(everything);
    CHECK(press && press->action == fire && press->released);
    CHECK(buffer.empty());

    buffer.press(fire, 1);
    CHECK(!buffer.take(everything)->released);
}
