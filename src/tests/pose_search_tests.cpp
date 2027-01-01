// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search for the moment of a clip to go on from, without a game and without models: bodies that walk by a formula.
#include "xrCore/xrCore.h"

#include "xrCore/Animation/PoseSearch.h"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"

#include "check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>

namespace
{
using pose_search::Ground;
using pose_search::Moment;
using pose_search::Table;

constexpr float usual = 1.2f; // metres a second
constexpr float step_length = 1.4f; // of both feet

using Rule = std::function<float(float)>;

// It goes ahead and turns by what the rules say of a moment; its feet swing as far as it goes. One that repeats goes
// evenly and makes whole steps.
pose_search::Clip walk(const u32 motion, const float seconds, const Rule& speed, const Rule& turn, const bool loops = false)
{
    pose_search::Clip clip;
    clip.motion = motion;
    gait::Gait& gait = clip.measured;
    gait.kind = loops ? gait::Kind::Loop : gait::Kind::Other;
    gait.loops = loops;
    gait.travels = !loops;
    gait.seconds = seconds;
    gait.velocity = {0.f, 0.f, speed(0.f)};
    gait.spin = turn(0.f);

    const u32 frames = u32(seconds * SAMPLE_FPS + 0.5f) + (loops ? 0 : 1);
    Ground body;
    float phase = 0.f;
    for (u32 frame = 0; frame < frames; ++frame)
    {
        const float now = float(frame) * SAMPLE_SPF, goes = speed(now);
        if (!loops)
            gait.way.push_back({{body.x, 0.f, body.z}, body.heading, goes});
        pose_search::Key& key = clip.keys.emplace_back();
        for (u32 side = 0; side < 2; ++side)
        {
            const float swing = PI_MUL_2 * phase + (side ? PI : 0.f), reach = std::min(goes / usual, 1.f);
            const float lifted = 0.08f * reach * std::max(std::cos(swing), 0.f);
            key.feet[side] = {side ? 0.1f : -0.1f, 0.1f + lifted, 0.3f * reach * std::sin(swing)};
            key.hands[side] = -0.05f;
        }
        key.hips = 0.9f;
        key.floor = 0.1f;
        body = pose_search::after(body, {0.f, goes * SAMPLE_SPF, turn(now) * SAMPLE_SPF});
        phase += goes / step_length * SAMPLE_SPF;
    }
    for (u32 side = 0; side < 2; ++side)
    {
        gait::Foot foot;
        foot.stands.push_back({0.f, seconds});
        gait.feet.push_back(foot);
    }
    return clip;
}
Rule always(const float value)
{
    return [value](float) { return value; };
}

void add(Table& table, const pose_search::Clip& clip)
{
    xr_vector<Moment> moments;
    for (u32 key = 0; key < u32(clip.keys.size()); ++key)
        moments.push_back(clip.moment(key, {}));
    table.add(clip.motion, 0, clip.measured.loops, moments);
}

// What is asked by a body that goes like this from now on, with the feet it has.
Moment asked(const Moment& shown, const Rule& speed, const Rule& turn)
{
    Moment moment = shown;
    Ground body;
    constexpr float tick = 0.01f;
    for (u32 i = 0; i <= 100; ++i)
    {
        const float now = float(i) * tick;
        for (size_t at = 0; at < pose_search::way_count; ++at)
            if (std::fabs(pose_search::g_way_ahead->times[at] - now) < 0.5f * tick)
                moment.way[at] = body;
        body = pose_search::after(body, {0.f, speed(now) * tick, turn(now) * tick});
    }
    moment.goes_right = 0.f;
    moment.goes_ahead = speed(0.f);
    return moment;
}
} // namespace

TEST(pose_search, a_step_leads_from_one_place_to_the_other)
{
    tests::Random random;
    for (u32 i = 0; i < 200; ++i)
    {
        const Ground from{random(-9.f, 9.f), random(-9.f, 9.f), random(-3.f, 3.f)};
        const Ground step{random(-2.f, 2.f), random(-2.f, 2.f), random(-3.f, 3.f)};
        const Ground found = pose_search::step_between(from, pose_search::after(from, step));
        CHECK_NEAR(found.x, step.x, 1e-4f);
        CHECK_NEAR(found.z, step.z, 1e-4f);
        CHECK_NEAR(found.heading, step.heading, 1e-4f);
    }
    // One that looks along the axis x has it in front, and the axis z on the left.
    const Ground seen = pose_search::step_between({0.f, 0.f, PI_DIV_2}, {1.f, 2.f, PI_DIV_2});
    CHECK_NEAR(seen.z, 1.f, 1e-5f);
    CHECK_NEAR(seen.x, -2.f, 1e-5f);
}

TEST(pose_search, a_pose_is_seen_from_its_body)
{
    // The body stands at (3, 4) and looks along the axis x; its left foot is a step ahead, the right one behind.
    std::array<Fmatrix, 7> places;
    for (Fmatrix& place : places)
        place.identity();
    places[0].c.set(3.f, 1.f, 4.f);
    places[1].c.set(3.f, 0.95f, 4.1f);
    places[2].c.set(3.f, 0.95f, 3.9f);
    places[3].c.set(3.4f, 0.1f, 4.1f);
    places[4].c.set(2.7f, 0.2f, 3.9f);
    places[5].c.set(3.f, 0.8f, 4.3f);
    const pose_search::Bones bones{.pelvis = 0, .thighs = {1, 2}, .feet = {3, 4}, .hands = {5, BI_NONE}};
    const pose_search::Key key = pose_search::look(bones, places, {3.f, 4.f, PI_DIV_2});
    CHECK_NEAR(key.feet[0].z, 0.4f, 1e-5f);
    CHECK_NEAR(key.feet[0].x, -0.1f, 1e-5f);
    CHECK_NEAR(key.feet[1].z, -0.3f, 1e-5f);
    CHECK_NEAR(key.feet[1].x, 0.1f, 1e-5f);
    CHECK_NEAR(key.floor, 0.1f, 1e-5f);
    CHECK_NEAR(key.hips, 0.9f, 1e-5f);
    CHECK_NEAR(key.hands[0], -0.2f, 1e-5f);
    CHECK_NEAR(key.hands[1], 0.f, 1e-5f);
    CHECK_NEAR(key.faces, 0.f, 1e-4f);
}

TEST(pose_search, the_moment_it_was_made_from_is_found)
{
    const pose_search::Clip clips[]{
        walk(1, 4.f, [](const float now) { return 1.1f + 0.3f * std::sin(1.3f * now); }, always(0.f)),
        walk(2, 5.f, always(usual), [](const float now) { return 0.6f * std::sin(0.9f * now + 0.4f); }),
    };
    Table table;
    for (const pose_search::Clip& clip : clips)
        add(table, clip);
    table.settle();
    CHECK(table.size() == 121 + 151);

    for (const pose_search::Clip& clip : clips)
    {
        for (u32 key = 0; key + 10 < u32(clip.keys.size()); key += 7)
        {
            const Table::Answer answer = table.search({.wanted = clip.moment(key, {})});
            CHECK(answer.row < table.size());
            const Table::Place place = table.place_of(answer.row);
            CHECK(place.motion == clip.motion);
            CHECK_NEAR(place.seconds, float(key) * SAMPLE_SPF, 1e-4f);
            CHECK_NEAR(answer.cost, 0.f, 1e-5f);
            CHECK(table.row_of(place.motion, place.seconds) == answer.row);
        }
    }
}

TEST(pose_search, the_way_ahead_chooses_the_clip)
{
    enum : u32 { Straight = 1, Right, Left, Stops };
    const auto slows = [](const float now) { return usual * clampr((2.5f - now) * 2.f, 0.f, 1.f); };
    const pose_search::Clip straight = walk(Straight, 4.f, always(usual), always(0.f));
    Table table;
    add(table, straight);
    add(table, walk(Right, 4.f, always(usual), always(0.8f)));
    add(table, walk(Left, 4.f, always(usual), always(-0.8f)));
    add(table, walk(Stops, 4.f, slows, always(0.f)));
    table.settle();

    const auto found = [&](const Moment& wanted) { return table.place_of(table.search({.wanted = wanted}).row); };
    for (const u32 key : {20u, 33u, 47u, 60u})
    {
        const Moment shown = straight.moment(key, {});
        // Not at exactly the speeds of the clips.
        CHECK(found(asked(shown, always(1.15f), always(0.f))).motion != Right);
        CHECK(found(asked(shown, always(1.15f), always(0.f))).motion != Left);
        CHECK(found(asked(shown, always(1.15f), always(0.7f))).motion == Right);
        CHECK(found(asked(shown, always(1.15f), always(-0.7f))).motion == Left);
        // It begins to slow down a tenth of a second from now, and so does the clip at the moment that is found.
        const Table::Place stop = found(asked(shown, [&](const float now) { return slows(1.9f + now); }, always(0.f)));
        CHECK(stop.motion == Stops);
        CHECK_NEAR(stop.seconds, 1.9f, 0.35f);
    }
    // One that stops walks straight as well until then: what goes on is a straight way, whichever of the two has it.
    const Table::Place on = found(asked(straight.moment(20, {}), always(usual), always(0.f)));
    CHECK(on.motion == Straight || on.seconds < 1.1f);
}

TEST(pose_search, what_plays_is_held_until_something_is_clearly_better)
{
    Table table;
    const pose_search::Clip plays = walk(1, 4.f, always(1.2f), always(0.f)), alike = walk(2, 4.f, always(1.21f), always(0.f));
    add(table, plays);
    add(table, alike);
    add(table, walk(3, 4.f, always(usual), always(0.8f)));
    add(table, walk(4, 4.f, always(0.7f), always(-0.5f)));
    table.settle();

    tests::Random random;
    for (u32 key = 10; key < 100; key += 3)
    {
        const u32 going = table.row_of(1, float(key) * SAMPLE_SPF);
        Moment wanted = plays.moment(key, {});
        for (Ground& place : wanted.way)
        {
            place.x += random(-0.004f, 0.004f);
            place.z += random(-0.004f, 0.004f);
        }
        CHECK(table.search({.wanted = wanted, .going = going}).row == going);

        // The other one fits exactly, and is no better to the eye.
        wanted = alike.moment(key, {});
        CHECK(table.search({.wanted = wanted, .going = going}).row == going);
        // What is asked has changed: nothing speaks for the clip that plays any more.
        const Table::Answer answer = table.search({.wanted = wanted, .going = going, .changed = true});
        CHECK(answer.row == table.row_of(2, float(key) * SAMPLE_SPF));

        // A turn is another matter.
        wanted = asked(plays.moment(key, {}), always(usual), always(0.8f));
        CHECK(table.place_of(table.search({.wanted = wanted, .going = going}).row).motion == 3);
    }
}

TEST(pose_search, closed_rows_are_never_answered)
{
    const pose_search::Clip clip = walk(1, 2.f, [](const float now) { return 0.8f + 0.2f * now; }, always(0.f));
    const pose_search::Clip loop = walk(2, step_length / usual * 2.f, always(usual), always(0.f), true);
    Table table;
    add(table, clip);
    add(table, loop);
    table.settle();

    const u32 count = u32(clip.keys.size());
    for (u32 key = 0; key < count; ++key)
    {
        const u32 row = table.search({.wanted = clip.moment(key, {})}).row;
        CHECK(row != Table::nobody && !table.runs_out(row));
        CHECK((table.row_of(1, float(key) * SAMPLE_SPF) == Table::nobody) == (key + 3 >= count));
    }
    CHECK(table.runs_out(table.row_of(1, float(count - 5) * SAMPLE_SPF)));
    CHECK(!table.runs_out(table.row_of(1, float(count - 10) * SAMPLE_SPF)));
    CHECK(table.row_of(3, 0.f) == Table::nobody);

    // A loop goes round and has no end.
    const float whole = loop.measured.seconds;
    const u32 first = table.row_of(2, 0.f);
    CHECK(first == count && table.row_of(2, float(loop.keys.size()) * SAMPLE_SPF) == first);
    CHECK(table.row_of(2, whole + 0.5f) == table.row_of(2, 0.5f));
    for (u32 key = 0; key < u32(loop.keys.size()); ++key)
        CHECK(!table.runs_out(first + key));

    // There is no way back to what was shown a moment ago, nor a step to the moment next to it.
    const Moment wanted = clip.moment(30, {});
    const u32 best = table.search({.wanted = wanted}).row;
    CHECK(best == 30);
    const std::array<u32, 3> played{best - 1, best, best + 1};
    const u32 other = table.search({.wanted = wanted, .played = played}).row;
    CHECK(other != Table::nobody && std::ranges::find(played, other) == played.end());
    const u32 beside = table.search({.wanted = wanted, .going = best - 4, .changed = true}).row;
    CHECK(beside == best - 4 || beside > best + 2 || beside < best - 10);

    // A number that is none has no answer.
    Moment broken = wanted;
    broken.goes_ahead = std::numeric_limits<float>::quiet_NaN();
    CHECK(table.search({.wanted = broken}).row == Table::nobody);
}

TEST(pose_search, five_thousand_rows_are_searched_as_a_plain_loop_does)
{
    tests::Random random;
    const auto any = [&]
    {
        Moment moment;
        for (Ground& place : moment.way)
            place = {random(-1.f, 1.f), random(-2.f, 2.f), random(-1.f, 1.f)};
        moment.goes_right = random(-1.f, 1.f);
        moment.goes_ahead = random(-2.f, 2.f);
        for (u32 side = 0; side < 2; ++side)
        {
            moment.feet[side] = {random(-0.2f, 0.2f), random(0.f, 0.2f), random(-0.4f, 0.4f)};
            moment.feet_go[side] = {random(-1.f, 1.f), random(-1.f, 1.f), random(-2.f, 2.f)};
            moment.hands[side] = random(-0.3f, 0.3f);
        }
        return moment;
    };

    constexpr u32 parts = 10, rows = 500;
    const auto loops = [](const u32 row) { return (row / rows) % 2 != 0; };
    Table table;
    for (u32 part = 0; part < parts; ++part)
    {
        xr_vector<Moment> moments;
        for (u32 row = 0; row < rows; ++row)
            moments.push_back(any());
        table.add(part, 0, loops(part * rows), moments);
    }
    table.settle();
    CHECK(table.size() == parts * rows);

    for (u32 i = 0; i < 100; ++i)
    {
        const Moment wanted = any();
        float least = FLT_MAX;
        for (u32 row = 0; row < table.size(); ++row)
            if (!table.runs_out(row))
                least = std::min(least, table.cost(wanted, row) - (loops(row) ? 0.005f : 0.f));
        const Table::Answer answer = table.search({.wanted = wanted});
        CHECK(answer.row != Table::nobody && !table.runs_out(answer.row));
        CHECK_NEAR(table.cost(wanted, answer.row) - (loops(answer.row) ? 0.005f : 0.f), least, 1e-5f);
        CHECK_NEAR(answer.cost, table.cost(wanted, answer.row), 1e-5f);
    }
}

TEST(pose_search, only_what_is_like_the_walk_is_taken_from_a_scene)
{
    pose_search::Likeness like;
    like.goes_by(walk(1, step_length / usual * 2.f, always(usual), always(0.f), true));
    CHECK(like.known);
    CHECK_NEAR(like.speed, usual, 1e-3f);

    // He walks, kneels while he goes and walks on, slower.
    pose_search::Clip scene = walk(2, 5.f, [](const float now) { return now < 2.5f ? usual : 0.9f; }, always(0.f));
    for (u32 key = 60; key < 90; ++key)
        scene.keys[key].hips = 0.4f;
    const xr_vector<pose_search::Stretch> found = pose_search::alike(scene, like);
    CHECK(found.size() == 2);
    if (found.size() == 2)
    {
        CHECK(found[0].from == 0 && found[0].to == 60);
        CHECK(found[1].from == 90 && found[1].to == u32(scene.keys.size()));
        CHECK_NEAR(found[0].pace.rate * found[0].pace.stride, 1.f, 0.01f);
        CHECK_NEAR(found[1].pace.rate * found[1].pace.stride, usual / 0.9f, 0.01f);
        // The slower one is brought to the speed of the body.
        CHECK_NEAR(scene.moment(120, found[1].pace).goes_ahead, usual, 0.01f);
    }

    const pose_search::Clip whole = walk(3, 3.f, always(usual), always(0.f));
    CHECK(pose_search::alike(whole, like).size() == 1);
    pose_search::Clip aside = whole, limps = whole, runs = walk(4, 3.f, always(2.f * usual), always(0.f)), floats = whole;
    for (pose_search::Key& key : aside.keys)
        key.faces = PI_DIV_2;
    limps.measured.feet[1].stands.front().ends = 1.5f;
    for (pose_search::Key& key : floats.keys)
        key.feet[0].x = key.feet[1].x = 2.f;
    CHECK(pose_search::alike(aside, like).empty());
    CHECK(pose_search::alike(limps, like).empty());
    CHECK(pose_search::alike(runs, like).empty());
    CHECK(pose_search::alike(floats, like).empty());
    pose_search::Clip stays = whole;
    stays.measured.travels = false;
    CHECK(pose_search::alike(stays, like).empty());
}
