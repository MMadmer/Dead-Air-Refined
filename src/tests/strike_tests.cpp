// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A blow of a beast: the way it goes through a frame, whom it meets, and that one blow hits or misses once.
#include "xrCore/stdafx.h"

#include "check.h"

#include "creature/ai/monsters/strike.h"

#include <array>
#include <cmath>

using namespace strike;

namespace
{
// A person who stands at the origin: the trunk and the legs.
constexpr float middle = .95f, top = 1.6f;

std::array<Limb, 2> person()
{
    return {Limb{{0.f, middle, 0.f}, {0.f, top, 0.f}, measure->trunk}, Limb{{0.f, middle, 0.f}, {.12f, .1f, 0.f}, .12f}};
}

constexpr Window window{.opens = .3f, .closes = .6f};
} // namespace

TEST(strike, the_least_way_between_two_segments)
{
    const Fvector left{-1.f, 0.f, 0.f}, right{1.f, 0.f, 0.f};
    CHECK_NEAR(apart(left, right, {0.f, -1.f, .5f}, {0.f, 1.f, .5f}), .5f, 1e-4f, "crossed");
    CHECK_NEAR(apart(left, right, {-1.f, .3f, 0.f}, {1.f, .3f, 0.f}), .3f, 1e-4f, "side by side");
    CHECK_NEAR(apart(left, right, {2.f, 0.f, 0.f}, {4.f, 0.f, 0.f}), 1.f, 1e-4f, "end to end");
    CHECK_NEAR(apart(left, right, {2.f, 1.f, 0.f}, {2.f, 5.f, 0.f}), std::sqrt(2.f), 1e-4f, "past the ends of both");
    CHECK_NEAR(apart(left, right, {.4f, 2.f, 0.f}, {.4f, 2.f, 0.f}), 2.f, 1e-4f, "a point and a segment");
    CHECK_NEAR(apart({0.f, 0.f, 3.f}, {0.f, 0.f, 3.f}, left, right), 3.f, 1e-4f, "a segment and a point");
    CHECK_NEAR(apart(left, left, right, right), 2.f, 1e-4f, "two points");
}

TEST(strike, what_goes_through_a_body_in_one_frame_has_met_it)
{
    const auto body = person();
    const Fvector before{0.f, 1.2f, -2.f}, after{0.f, 1.2f, 2.f};
    CHECK(gap(before, before, .15f, body) > measure->tolerance);
    CHECK(gap(after, after, .15f, body) > measure->tolerance);
    CHECK(gap(before, after, .15f, body) < 0.f);
}

TEST(strike, a_blow_that_stops_short_or_goes_over_does_not_meet_him)
{
    const auto body = person();
    const float thickness = .15f;
    const float short_of = measure->trunk + thickness + measure->tolerance;
    CHECK_NEAR(gap({0.f, 1.2f, -2.f}, {0.f, 1.2f, -short_of}, thickness, body), measure->tolerance, 1e-4f,
        "in front of him");
    CHECK(gap({0.f, 1.2f, -2.f}, {0.f, 1.2f, -short_of - .1f}, thickness, body) > measure->tolerance);
    CHECK(gap({0.f, 2.4f, -2.f}, {0.f, 2.4f, 2.f}, thickness, body) > measure->tolerance);
    CHECK(gap({0.f, .2f, -2.f}, {0.f, .2f, 2.f}, thickness, body) < measure->tolerance); // at his legs
}

TEST(strike, only_the_part_of_a_frame_that_is_in_the_window_counts)
{
    CHECK(!window.part(0.f, .2f));
    CHECK(!window.part(.7f, .8f));

    const auto opening = window.part(.2f, .4f);
    CHECK(opening.has_value());
    CHECK_NEAR(opening->first, .5f, 1e-4f, "it opens in the middle");
    CHECK_NEAR(opening->second, 1.f, 1e-4f, "and stays open");

    // A frame longer than the whole window.
    const auto all = window.part(0.f, 1.f);
    CHECK(all.has_value());
    CHECK_NEAR(all->first, .3f, 1e-4f, "from the opening");
    CHECK_NEAR(all->second, .6f, 1e-4f, "to the closing");

    const auto still = window.part(.4f, .4f);
    CHECK(still.has_value());
    CHECK_NEAR(still->second, 1.f, 1e-4f, "a clip that stands");
}

TEST(strike, one_strike_hits_once)
{
    Swing swing;
    CHECK(swing.look(window, .1f, false) == Verdict::None);
    CHECK(swing.look(window, .35f, false) == Verdict::None);
    CHECK(!swing.over());
    CHECK(swing.look(window, .4f, true) == Verdict::Hit);
    CHECK(swing.over());
    CHECK(swing.look(window, .45f, true) == Verdict::None);
    CHECK(swing.look(window, .7f, false) == Verdict::None);
    CHECK(swing.leave(true) == Verdict::None);
}

TEST(strike, a_strike_that_meets_nobody_is_one_miss)
{
    Swing swing;
    CHECK(swing.look(window, .4f, false) == Verdict::None);
    CHECK(swing.look(window, .65f, false) == Verdict::Miss);
    CHECK(swing.look(window, .7f, true) == Verdict::None);
    CHECK(swing.leave(true) == Verdict::None);

    // The frame that closes the window may still be the one that meets him.
    Swing late;
    CHECK(late.look(window, .9f, true) == Verdict::Hit);
}

TEST(strike, a_clip_that_is_cut_short_strikes_only_when_the_strike_was_shown)
{
    Swing begun;
    CHECK(begun.look(window, .35f, false) == Verdict::None);
    CHECK(begun.leave(false) == Verdict::None);
    CHECK(begun.over());

    Swing made;
    CHECK(made.look(window, .5f, false) == Verdict::None);
    CHECK(made.leave(true) == Verdict::Miss);
    CHECK(made.leave(true) == Verdict::None);
}
