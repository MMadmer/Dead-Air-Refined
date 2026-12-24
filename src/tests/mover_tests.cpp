// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Doors, lifts and whatever moves by a curve (Common/world/Mover.h): where a leaf is and will be, its speed at the corners, and
// patience with who stands in the way.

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
    mover.add({.kind = MoverTrack::Kind::Hinge, .from = 0.f, .to = angle}, leaf_box({0.45f, 1.f, 0.f}, {0.45f, 1.f, 0.03f}));
    return mover;
}

Mover lift(float height)
{
    Mover mover;
    mover.add({.kind = MoverTrack::Kind::Slide, .from = 0.f, .to = height}, leaf_box({0.f, -0.1f, 0.f}, {1.5f, 0.1f, 1.5f}));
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
    mover.add(std::move(track), leaf_box({}, {1.f, 0.1f, 1.f}));
    return mover;
}

// A way against the only leaf of a mover that stands at this phase.
std::optional<float> met_at(const Mover& mover, float phase, const Fvector& from, const Fvector& to, const MoverWalker& walker = {})
{
    return Mover::touches(mover.box(0, phase), from, to, walker);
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

TEST(mover, a_leaf_is_in_the_way_where_it_will_be)
{
    // Opens towards -z in a second. The way leads through the doorway.
    Mover mover = door(PI_DIV_2);
    const Fvector before{0.45f, 0.f, 2.f}, behind{0.45f, 0.f, -2.f};
    CHECK(mover.meets(before, behind, 0.f, 2.f), "it is shut");
    CHECK(!met_at(mover, 1.f, before, behind, {.radius = 0.2f}), "it stands open");
    const std::optional<float> met = met_at(mover, 0.f, before, behind);
    CHECK(met.has_value());
    CHECK_NEAR(met.value_or(-1.f), (2.f - 0.03f - 0.3f) / 4.f, 0.01f);

    // By the time the walker is there, the leaf is out of the way; who runs does not make it.
    mover.rate = 1.f;
    const MoverWalker slim{.radius = 0.2f};
    CHECK(!mover.meets(before, behind, 0.f, 4.f, slim));
    CHECK(mover.meets(before, behind, 0.f, 0.5f, slim));
    // And closing, it meets who is slow.
    mover.phase = 1.f;
    mover.rate = -1.f;
    CHECK(mover.meets(before, behind, 0.f, 4.f, slim));
    CHECK(!mover.meets(before, behind, 0.f, 0.1f, slim));

    // Past the end of the leaf, over it, and beside a door of another floor the way is free.
    CHECK(!met_at(mover, 0.f, {1.5f, 0.f, 2.f}, {1.5f, 0.f, -2.f}));
    CHECK(!met_at(mover, 0.f, {0.45f, 2.5f, 2.f}, {0.45f, 2.5f, -2.f}));
    CHECK(!met_at(mover, 0.f, {0.45f, -3.f, 2.f}, {0.45f, -3.f, -2.f}));

    // A lift that comes down blocks the way under it once it is lower than a man, and is no hindrance to who stands on it.
    Mover cabin = lift(6.f);
    cabin.phase = 1.f;
    cabin.rate = -0.5f;
    const Fvector under{-3.f, 0.f, 0.f}, out{3.f, 0.f, 0.f};
    CHECK(!cabin.meets(under, out, 0.f, 0.8f));
    CHECK(cabin.meets(under, out, 1.f, 2.f));
    CHECK(!met_at(cabin, 1.f, {-1.f, 6.f, 0.f}, {1.f, 6.f, 0.f}), "the deck underfoot");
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

// The room of a mover holds every place its leaves ever are at, and nobody out of it is asked about further.
TEST(mover, the_room_of_a_mover_holds_its_whole_way)
{
    Mover both = door(PI_DIV_2);
    both.add({.kind = MoverTrack::Kind::Slide, .from = 0.f, .to = 6.f}, leaf_box({4.f, 0.f, 0.f}, {1.f, 0.1f, 1.f}));
    for (Mover mover : {door(PI_DIV_2), door(-2.8f), lift(6.f), carousel(), both})
    {
        mover.base.rotateY(0.7f);
        mover.base.c.set(10.f, -2.f, 5.f);
        for (size_t leaf = 0; leaf < mover.leaves.size(); ++leaf)
        {
            for (int i = 0; i <= 200; ++i)
            {
                const Fobb box = mover.box(leaf, float(i) / 200.f);
                for (int corner = 0; corner < 8; ++corner)
                {
                    Fvector point = box.m_translate;
                    point.mad(box.m_rotate.i, corner & 1 ? box.m_halfsize.x : -box.m_halfsize.x);
                    point.mad(box.m_rotate.j, corner & 2 ? box.m_halfsize.y : -box.m_halfsize.y);
                    point.mad(box.m_rotate.k, corner & 4 ? box.m_halfsize.z : -box.m_halfsize.z);
                    CHECK(mover.is_near(point, 1e-3f), "leaf %zu at %d", leaf, i);
                }
            }
        }
    }
    CHECK(!door(PI_DIV_2).is_near({4.f, 0.f, 0.f}, 1.f));
    CHECK(!Mover().is_near({}, 1000.f), "without a leaf there is nothing to meet");
}

// What the farthest corner goes is never more than what the leaf was given when it was added.
TEST(mover, no_corner_is_faster_than_its_leaf)
{
    for (const Mover& mover : {door(PI_DIV_2), door(-2.8f), lift(6.f), carousel()})
    {
        const MoverLeaf& leaf = mover.leaves.front();
        Fvector corner = leaf.box.m_translate;
        corner.add(leaf.box.m_halfsize);
        Fvector last{};
        for (int i = 0; i <= 400; ++i)
        {
            Fvector now;
            mover.place(0, float(i) / 400.f).transform_tiny(now, corner);
            if (i)
                CHECK(now.distance_to(last) <= leaf.fastest / 400.f + 1e-4f, "at %d", i);
            last = now;
        }
        CHECK(leaf.fastest > 0.f);
    }
}

// Nobody waits for what stands: an animation nobody plays on, and one that is at its end.
TEST(mover, an_animation_that_stands_moves_nobody)
{
    Mover mover = lift(3.f);
    mover.lead(1.f, 4.f, 2.f, true);
    CHECK_NEAR(mover.phase, 0.25f, 1e-6f);
    CHECK_NEAR(mover.rate, 0.5f, 1e-6f);
    mover.lead(1.f, 4.f, 2.f, false);
    CHECK(!mover.moves());
    CHECK_NEAR(mover.phase, 0.25f, 1e-6f);
    mover.lead(4.f, 4.f, 2.f, true);
    CHECK(!mover.moves(), "at the end");
    mover.lead(4.f, 4.f, -2.f, true);
    CHECK(mover.moves(), "and back from there");
    mover.cycle = true;
    mover.lead(4.f, 4.f, 2.f, true);
    CHECK(mover.moves(), "a cycle has no end");
}

TEST(mover, patience_ends_and_comes_back_only_with_a_free_way)
{
    constexpr float frame = 0.05f;
    const auto stands = [](MoverPatience& patience, bool in_the_way, float seconds) {
        float stood = 0.f;
        for (float gone = 0.f; gone < seconds; gone += frame)
            stood += patience.waits(in_the_way, frame) ? frame : 0.f;
        return stood;
    };
    MoverPatience patience;
    CHECK_NEAR(stands(patience, true, 20.f), MoverPatience::longest, 2 * frame);
    // A gap between two platforms gives no new patience.
    stands(patience, false, 0.5f);
    CHECK(stands(patience, true, 5.f) == 0.f);
    stands(patience, false, MoverPatience::free_for_good + frame);
    CHECK_NEAR(stands(patience, true, 20.f), MoverPatience::longest, 2 * frame);
}
