// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "Common/world/Mover.h"

#include "check.h"

namespace
{
Fobb leaf_box(const Fvector& centre, const Fvector& half)
{
    Fobb box;
    box.m_rotate.identity();
    box.m_translate = centre;
    box.m_halfsize = half;
    return box;
}

// A door of 0.9 by 2 metres, hung at the origin along +x, that opens towards +z by the angle.
Mover door(float angle)
{
    Mover mover;
    mover.leaves.push_back({{.kind = MoverTrack::Kind::Hinge, .from = 0.f, .to = angle}, leaf_box({0.45f, 1.f, 0.f}, {0.45f, 1.f, 0.03f})});
    return mover;
}

Mover lift(float height)
{
    Mover mover;
    mover.leaves.push_back({{.kind = MoverTrack::Kind::Slide, .from = 0.f, .to = height}, leaf_box({0.f, -0.1f, 0.f}, {1.5f, 0.1f, 1.5f})});
    return mover;
}

// A quarter of a turn around y on a circle of the radius 5: a platform an animation carries.
Mover carousel()
{
    Mover mover;
    MoverTrack track{.kind = MoverTrack::Kind::Keys};
    for (int i = 0; i <= 32; ++i)
    {
        const float angle = PI_DIV_2 * float(i) / 32.f;
        Fmatrix pose;
        pose.rotateY(angle);
        MoverTrack::Key key;
        key.turn.set(pose);
        pose.transform_dir(key.place, Fvector{5.f, 0.f, 0.f});
        track.keys.push_back(key);
    }
    mover.leaves.push_back({track, leaf_box({}, {1.f, 0.1f, 1.f})});
    return mover;
}

// The velocity of matter as two places of it a moment apart tell it.
void check_velocity(Mover mover, const Fvector& matter, float tolerance, const char* what)
{
    constexpr float moment = 0.01f;
    Fvector before, now, after;
    mover.place(0, mover.phase_in(-moment)).transform_tiny(before, matter);
    mover.place(0, mover.phase).transform_tiny(now, matter);
    mover.place(0, mover.phase_in(moment)).transform_tiny(after, matter);
    const Fvector reference = Fvector().sub(after, before).div(2.f * moment), told = mover.velocity_at(0, now);
    CHECK_NEAR(told.distance_to(reference), 0.f, tolerance, "%s at %f", what, mover.phase);
}
} // namespace

TEST(mover, a_leaf_goes_by_its_curve)
{
    const Mover hinge = door(PI_DIV_2), slide = lift(6.f), keys = carousel();
    for (int i = 0; i <= 20; ++i)
    {
        const float phase = float(i) / 20.f, angle = PI_DIV_2 * phase;
        Fvector handle;
        hinge.place(0, phase).transform_tiny(handle, Fvector{0.8f, 1.f, 0.f});
        CHECK(handle.similar(Fvector{0.8f * _cos(angle), 1.f, -0.8f * _sin(angle)}, 1e-4f), "hinge at %f", phase);
        CHECK(slide.box(0, phase).m_translate.similar(Fvector{0.f, 6.f * phase - 0.1f, 0.f}, 1e-4f), "slide at %f", phase);
        const Fvector deck = keys.box(0, phase).m_translate;
        CHECK(deck.similar(Fvector{5.f * _cos(angle), 0.f, -5.f * _sin(angle)}, 5e-3f), "keys at %f", phase);

        CHECK_NEAR(hinge.leaves[0].track.phase_of(hinge.leaves[0].track.pose(phase)), phase, 1e-4f);
        CHECK_NEAR(slide.leaves[0].track.phase_of(slide.leaves[0].track.pose(phase)), phase, 1e-4f);
    }
    // A hinge that opens the other way, and one whose way does not begin at its rest.
    for (const auto [from, to] : {std::pair{0.f, -2.f}, std::pair{-0.3f, 2.9f}, std::pair{1.f, 3.4f}})
    {
        const MoverTrack track{.axis = {0.f, 0.f, 1.f}, .from = from, .to = to};
        for (int i = 0; i <= 20; ++i)
            CHECK_NEAR(track.phase_of(track.pose(float(i) / 20.f)), float(i) / 20.f, 1e-4f, "from %f to %f", from, to);
    }
}

TEST(mover, the_velocity_at_a_point_is_the_one_of_the_matter_there)
{
    tests::Random random;
    Mover movers[]{door(PI_DIV_2), lift(6.f), carousel()};
    const char* names[]{"hinge", "slide", "keys"};
    for (int i = 0; i < 3; ++i)
    {
        movers[i].base.setHPB(0.7f, 0.2f, 0.f);
        movers[i].base.c.set(40.f, 3.f, -25.f);
        for (const float rate : {0.5f, -0.2f})
            for (int n = 0; n < 50; ++n)
            {
                movers[i].rate = rate;
                movers[i].phase = random(0.1f, 0.9f);
                check_velocity(movers[i], {random(-1.f, 1.f), random(0.f, 2.f), random(-1.f, 1.f)}, 0.05f, names[i]);
            }
        movers[i].rate = 0.f;
        CHECK(movers[i].velocity_at(0, {41.f, 3.f, -25.f}).square_magnitude() == 0.f, "%s rests", names[i]);
        CHECK(movers[i].turning(0).square_magnitude() == 0.f, "%s rests", names[i]);
    }
    Mover turning = door(PI_DIV_2);
    turning.rate = 0.5f;
    CHECK(turning.turning(0).similar(Fvector{0.f, PI_DIV_4, 0.f}, 1e-4f));
    turning = carousel();
    turning.rate = 0.5f;
    turning.phase = 0.4f;
    CHECK(turning.turning(0).similar(Fvector{0.f, PI_DIV_4, 0.f}, 5e-3f));
}

TEST(mover, a_leaf_is_in_the_way_where_it_will_be)
{
    // Opens towards -z in a second. The way leads through the doorway.
    Mover mover = door(PI_DIV_2);
    const Fvector before{0.45f, 0.f, 2.f}, behind{0.45f, 0.f, -2.f};
    CHECK(mover.blocks(before, behind, 0.f, 2.f), "it is shut");
    CHECK(!mover.crosses(before, behind, 1.f, {.radius = 0.2f}), "it stands open");
    const std::optional<float> met = mover.crosses(before, behind, 0.f);
    CHECK(met.has_value());
    CHECK_NEAR(met.value_or(-1.f), (2.f - 0.03f - 0.3f) / 4.f, 0.01f);

    // By the time the walker is there, the leaf is out of the way; who runs does not make it.
    mover.rate = 1.f;
    const MoverWalker slim{.radius = 0.2f};
    CHECK(!mover.blocks(before, behind, 0.f, 4.f, slim));
    CHECK(mover.blocks(before, behind, 0.f, 0.5f, slim));
    // And closing, it meets who is slow.
    mover.phase = 1.f;
    mover.rate = -1.f;
    CHECK(mover.blocks(before, behind, 0.f, 4.f, slim));
    CHECK(!mover.blocks(before, behind, 0.f, 0.1f, slim));

    // Past the end of the leaf, over it, and beside a door of another floor the way is free.
    CHECK(!mover.crosses({1.5f, 0.f, 2.f}, {1.5f, 0.f, -2.f}, 0.f));
    CHECK(!mover.crosses({0.45f, 2.5f, 2.f}, {0.45f, 2.5f, -2.f}, 0.f));
    CHECK(!mover.crosses({0.45f, -3.f, 2.f}, {0.45f, -3.f, -2.f}, 0.f));

    // A lift that comes down blocks the way under it once it is lower than a man, and is no hindrance to who stands on it.
    Mover cabin = lift(6.f);
    cabin.phase = 1.f;
    cabin.rate = -0.5f;
    const Fvector under{-3.f, 0.f, 0.f}, out{3.f, 0.f, 0.f};
    CHECK(!cabin.blocks(under, out, 0.f, 0.8f));
    CHECK(cabin.blocks(under, out, 1.f, 2.f));
    CHECK(!cabin.crosses({-1.f, 6.f, 0.f}, {1.f, 6.f, 0.f}, 1.f), "the deck underfoot");
}

TEST(mover, a_mover_goes_to_its_end_and_a_cycle_round)
{
    Mover mover = lift(3.f);
    mover.phase = 0.75f;
    mover.rate = 0.5f;
    CHECK_NEAR(mover.phase_in(0.25f), 0.875f, 1e-5f);
    CHECK(mover.phase_in(5.f) == 1.f);
    mover.cycle = true;
    CHECK_NEAR(mover.phase_in(1.f), 0.25f, 1e-5f);
    mover.rate = -0.5f;
    CHECK_NEAR(mover.phase_in(2.f), 0.75f, 1e-5f);
}
