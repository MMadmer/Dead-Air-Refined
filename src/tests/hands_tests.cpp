// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The hands of the first-person view, without a player: how they come after the view and the body.
#include "xrCore/xrCore.h"

#include "xrGame/item/da_hud_sway.h"
#include "xrGame/item/hands_data.h"

#include "check.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
// What a section has at the hip when it says nothing.
hud_follow follow()
{
    return {g_hands_follow_usual->inertion_tendto_speed, g_hands_follow_usual->inertion_origin_offset};
}

Fmatrix looking(float heading, bool mirrored = false)
{
    Fmatrix view = Fidentity;
    view.k = {std::sin(heading), 0.f, std::cos(heading)};
    view.i = {std::cos(heading), 0.f, -std::sin(heading)};
    if (mirrored)
        view.i.invert();
    return view;
}

// The hands in a frame after another, at so many frames a second.
struct Hands
{
    hud_sources sources;
    hud_sway sway;
    hud_offset rest;
    hud_follow manner = follow();
    float step;

    explicit Hands(int rate) : step(1.f / float(rate)) { go(looking(0.f)); }

    void go(const Fmatrix& view, const hud_body& body = {}, float aim = 0.f)
    {
        sources.take(view, body, manner, aim, step);
        sway.step(sources, rest);
    }
    Fvector place(float aim = 0.f) const { return sway.offset(aim).place; }
};

// Where the hands are after a turn that goes on for so many seconds and a rest that follows it.
Fvector turned(int rate, float turn, float turning, float resting)
{
    Hands hands(rate);
    const int turns = int(std::lround(turning * float(rate))), rests = int(std::lround(resting * float(rate)));
    float heading = 0.f;
    for (int i = 0; i < turns + rests; ++i)
    {
        if (i < turns)
            heading += turn * hands.step;
        hands.go(looking(heading));
    }
    return hands.place();
}

// Where the farthest front sight is seen: metres aside and up at that distance.
Fvector sight(const hud_offset& offset)
{
    Fmatrix hands = Fidentity;
    hud_move(hands, offset);
    Fvector at;
    hands.transform_tiny(at, Fvector{0.f, 0.f, 0.9f});
    return at;
}
} // namespace

TEST(hands, the_hands_come_after_the_view_alike_at_any_rate)
{
    for (const float resting : {0.f, 0.1f, 0.5f})
    {
        const Fvector fine = turned(960, 2.f, 1.f, resting);
        CHECK(resting > 0.2f || fine.magnitude() > 0.001f);
        for (const int rate : {30, 60, 240})
        {
            const float off = turned(rate, 2.f, 1.f, resting).distance_to(fine);
            CHECK(off < 5e-5f, "at %d frames a second %g m off after a rest of %g s", rate, off, resting);
        }
    }
    CHECK(turned(60, 2.f, 1.f, 4.f).magnitude() < 1e-5f);
}

TEST(hands, a_steady_turn_leaves_them_behind_by_what_the_section_says)
{
    // Two radians a second and five shares: two fifths of the whole way, on the side they come from.
    const Fvector right = turned(100, 2.f, 3.f, 0.f);
    CHECK_NEAR(right.x, 0.4f * follow().reach, 2e-4f);
    CHECK_NEAR(turned(100, -2.f, 3.f, 0.f).x, -right.x, 1e-5f);
    // However fast the view goes round, they stay within their reach.
    CHECK(turned(100, 30.f, 1.f, 0.f).magnitude() <= std::fabs(follow().reach) + 1e-5f);
    // A section may keep them from ever coming back.
    Hands slow(60);
    slow.manner.speed = 0.f;
    for (int i = 0; i < 60; ++i)
    {
        slow.go(looking(0.1f * float(i)));
        CHECK(slow.place().magnitude() <= std::fabs(follow().reach) + 1e-5f);
    }
}

TEST(hands, the_first_view_is_met_with_no_delay)
{
    Hands hands(60);
    CHECK(fis_zero(hands.place().magnitude()));
    hands.go(looking(0.3f));
    CHECK(hands.place().magnitude() > 1e-4f);
    hands.sources.forget();
    hands.go(looking(-2.f));
    CHECK(fis_zero(hands.place().magnitude()));
    hands.go(looking(-2.f));
    CHECK(fis_zero(hands.place().magnitude()));
}

TEST(hands, no_frame_makes_them_jump)
{
    // A flick, a landing, a stop at a run: between two frames they go no more than a few millimetres.
    Hands hands(60);
    hud_body body;
    body.velocity = {0.f, 0.f, 5.f};
    hands.go(looking(0.f), body);
    hands.go(looking(0.f), body);
    Fvector last = hands.place();
    float most = 0.f, lowest = 0.f;
    for (int i = 0; i < 60; ++i)
    {
        body.landed = i == 5 ? 12.f : 0.f;
        if (i == 20)
            body.velocity = {};
        hands.go(looking(i >= 35 ? 0.4f : 0.f), body);
        const Fvector now = hands.place();
        most = std::max(most, now.distance_to(last));
        lowest = std::min(lowest, now.y);
        last = now;
    }
    CHECK(most < 0.012f, "%g m in a frame", most);
    CHECK(lowest < -0.01f && lowest >= -0.0205f, "a hard landing takes them %g m down", lowest);
}

TEST(hands, a_harder_landing_takes_them_lower)
{
    const auto dip = [](float speed) {
        Hands hands(120);
        hud_body body;
        float lowest = 0.f;
        for (int i = 0; i < 120; ++i)
        {
            body.landed = i ? 0.f : speed;
            hands.go(looking(0.f), body);
            lowest = std::min(lowest, hands.place().y);
        }
        CHECK(std::fabs(hands.place().y) < 1e-4f, "they stay %g m low", hands.place().y);
        return -lowest;
    };
    CHECK(fis_zero(dip(1.f)));
    CHECK(dip(4.f) > 0.004f);
    CHECK(dip(6.f) > dip(4.f) + 0.002f);
    CHECK_NEAR(dip(30.f), dip(20.f), 1e-6f);
}

TEST(hands, in_the_sights_nothing_is_left_of_the_rest)
{
    Hands hands(60);
    hands.rest = {.place = {0.03f, -0.02f, 0.01f}, .turn = {0.1f, -0.05f, 0.2f}};
    for (int i = 0; i < 300; ++i)
        hands.go(looking(0.f), {}, 1.f);
    const hud_offset hip = hands.sway.offset(0.f), sights = hands.sway.offset(1.f);
    CHECK_NEAR(hip.place.distance_to(hands.rest.place), 0.f, 1e-5f);
    CHECK_NEAR(hip.turn.distance_to(hands.rest.turn), 0.f, 1e-5f);
    CHECK(sights.place.magnitude() < 1e-5f && sights.turn.magnitude() < 1e-5f);
}

// The front sight goes no farther from the line of sight than the hands would have been moved, and about the eye.
TEST(hands, the_sway_of_the_sights_goes_about_the_eye)
{
    Hands hands(60);
    for (int i = 0; i < 40; ++i)
        hands.go(looking(float(i) * 0.02f), {}, 1.f);
    const Fvector hip = hands.place(0.f);
    const hud_offset sights = hands.sway.offset(1.f);
    CHECK(std::fabs(hip.x) > 1e-3f);
    CHECK(std::fabs(sights.place.x) < 1e-6f && std::fabs(sights.place.y) < 1e-6f);
    CHECK_NEAR(sight(sights).x, hip.x, 1e-4f);
    CHECK_NEAR(sight(sights).y, hip.y, 1e-4f);
}

TEST(hands, mirrored_hands_sway_to_the_other_side)
{
    std::vector<Fvector> at;
    for (const bool mirrored : {false, true})
    {
        Hands hands(60);
        hands.sources.forget();
        for (int i = 0; i < 30; ++i)
            hands.go(looking(float(i) * 0.03f, mirrored));
        at.push_back(hands.place());
    }
    // In their own space, which is mirrored itself: in the world they lag to the same side.
    CHECK(std::fabs(at[0].x) > 1e-3f);
    CHECK_NEAR(at[0].x, -at[1].x, 1e-6f);
}
