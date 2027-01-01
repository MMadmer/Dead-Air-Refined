// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Which of the items lying about the player means (xrGame/player/FocusScore.h): the one nearest to the line of his look
// within reach, the same one for as long as nothing is clearly nearer, and the next one when something hides it.

#include "xrCore/xrCore.h"

#include "xrGame/player/FocusScore.h"

#include "check.h"

#include <cmath>
#include <initializer_list>
#include <vector>

namespace
{
// A man who looks along Z with a slope of `down` to it.
focus::Sight looking(const float down = 0.f)
{
    return {{0.f, 0.f, 0.f}, {0.f, 1.7f, 0.f}, Fvector{0.f, -std::sin(down), std::cos(down)}};
}

constexpr float reach = 2.f, beside = 1.f;

int meant_of(const focus::Sight& sight, const std::vector<Fvector>& items, const int meant,
    const std::initializer_list<int> hidden = {})
{
    focus::BestFew<int, 3> best;
    for (int i = 0; i < int(items.size()); ++i)
    {
        if (const auto miss = focus::miss(sight, items[i], i + 1 == meant, reach, beside))
            best.offer(i + 1, *miss);
    }
    return best.first([&](const int item) { return std::ranges::find(hidden, item) == hidden.end(); });
}
} // namespace

TEST(focus_score, reach_is_measured_from_the_feet_and_from_the_look)
{
    const focus::Sight sight = looking();
    CHECK(focus::miss(sight, {0.f, 1.7f, 1.f}, false, reach, beside).has_value());
    CHECK(!focus::miss(sight, {0.f, 1.7f, 1.2f}, false, reach, beside), "more than two metres from the feet");
    CHECK(focus::miss(sight, {0.95f, 1.7f, 0.2f}, false, reach, beside).has_value());
    CHECK(!focus::miss(sight, {1.05f, 1.65f, 0.2f}, false, reach, beside), "more than a metre beside the look");
}

TEST(focus_score, the_nearest_to_the_look_is_meant)
{
    const focus::Sight sight = looking(1.f);
    // Where the look meets the floor, and beside it.
    const float floor = 1.7f / std::tan(1.f);
    CHECK(meant_of(sight, {{0.4f, 0.f, floor}, {0.05f, 0.f, floor}, {-0.3f, 0.f, floor}}, 0) == 2);
    CHECK(meant_of(sight, {}, 0) == 0);
    // Two in one line.
    CHECK(meant_of(looking(), {{0.f, 1.7f, 1.f}, {0.f, 1.7f, 0.5f}}, 0) == 2);
}

// The look trembles between two items: whichever is meant first stays it, in whatever order they are found.
TEST(focus_score, two_as_near_do_not_take_turns)
{
    int meant = 0, changes = 0;
    for (int frame = 0; frame < 200; ++frame)
    {
        focus::Sight sight = looking(1.f);
        sight.eyes.x += 0.01f * std::sin(frame * 1.7f);
        const float floor = 1.7f / std::tan(1.f);
        std::vector<Fvector> items{{0.1f, 0.f, floor}, {-0.1f, 0.f, floor}};
        const int now = meant_of(sight, items, meant);
        CHECK(now != 0, "frame %d", frame);
        changes += meant && now != meant;
        meant = now;
    }
    CHECK(changes == 0, "%d changes", changes);
    // A clear turn of the look goes over to the other.
    focus::Sight sight = looking(1.f);
    sight.eyes.x += meant == 1 ? -0.1f : 0.1f;
    const float floor = 1.7f / std::tan(1.f);
    CHECK(meant_of(sight, {{0.1f, 0.f, floor}, {-0.1f, 0.f, floor}}, meant) == 3 - meant);
}

TEST(focus_score, a_hidden_one_gives_way_to_the_next_two)
{
    const focus::Sight sight = looking(1.f);
    const float floor = 1.7f / std::tan(1.f);
    const std::vector<Fvector> items{{0.4f, 0.f, floor}, {0.1f, 0.f, floor}, {0.2f, 0.f, floor}, {0.3f, 0.f, floor}};
    CHECK(meant_of(sight, items, 0) == 2);
    CHECK(meant_of(sight, items, 0, {2}) == 3);
    CHECK(meant_of(sight, items, 0, {2, 3}) == 4);
    CHECK(meant_of(sight, items, 0, {2, 3, 4}) == 0, "the fourth is not looked for");
}
