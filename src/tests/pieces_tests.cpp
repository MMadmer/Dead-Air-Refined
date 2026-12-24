// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which piece of a level the camera comes to first (docs/dead-air/XMS_ARCHITECTURE.md 8.3, "Streaming").
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Deferred/Base/piece_approach.h"

#include "check.h"

namespace
{
// Goes on for some seconds, looked at eight times each.
void go(PieceApproach& approach, Fvector& camera, u32& now, const Fvector& speed, float seconds)
{
    for (float gone = 0.f; gone < seconds; gone += 0.125f)
    {
        now += 125;
        camera.mad(speed, 0.125f);
        approach.look(camera, now);
    }
}
} // namespace

TEST(pieces, whoever_stands_is_near_what_is_near)
{
    PieceApproach approach;
    Fvector camera{10.f, 0.f, 0.f};
    u32 now = 1000;
    approach.look(camera, now);
    CHECK_NEAR(approach.nearest({110.f, 0.f, 0.f}), 100.f, 1e-3f);
    go(approach, camera, now, {0.f, 0.f, 0.f}, 2.f);
    CHECK_NEAR(approach.nearest({110.f, 0.f, 0.f}), 100.f, 1e-3f);
    CHECK_NEAR(approach.nearest({-90.f, 0.f, 0.f}), 100.f, 1e-3f);
}

TEST(pieces, whoever_drives_is_nearer_to_what_lies_ahead)
{
    PieceApproach approach;
    Fvector camera{};
    u32 now = 1000;
    approach.look(camera, now);
    go(approach, camera, now, {20.f, 0.f, 0.f}, 10.f);
    for (u32 piece = 0; piece < 40; ++piece)
        approach.came(now - 3000, now);

    // Three seconds of the way.
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 240.f, 1.f);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {-300.f, 0.f, 0.f})), 300.f, 1e-2f);
    // What the way passes is as near as it passes it.
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {30.f, 0.f, 40.f})), 40.f, 1e-2f);

    // A turn back counts within two seconds.
    go(approach, camera, now, {-20.f, 0.f, 0.f}, 2.f);
    CHECK(approach.nearest(Fvector().add(camera, {-300.f, 0.f, 0.f})) < 245.f);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 300.f, 1e-2f);
}

TEST(pieces, a_camera_set_down_elsewhere_goes_nowhere)
{
    PieceApproach approach;
    Fvector camera{};
    u32 now = 1000;
    approach.look(camera, now);
    go(approach, camera, now, {5.f, 0.f, 0.f}, 3.f);
    camera = {700.f, 0.f, 0.f};
    now += 125;
    approach.look(camera, now);
    CHECK_NEAR(approach.nearest({900.f, 0.f, 0.f}), 200.f, 1e-2f);
    CHECK_NEAR(approach.nearest({500.f, 0.f, 0.f}), 200.f, 1e-2f);
}

// However long a piece took, the way ahead is no longer than five seconds.
TEST(pieces, the_way_ahead_has_an_end)
{
    PieceApproach approach;
    Fvector camera{};
    u32 now = 100000;
    approach.look(camera, now);
    go(approach, camera, now, {10.f, 0.f, 0.f}, 10.f);
    for (u32 piece = 0; piece < 60; ++piece)
        approach.came(now - 60000, now);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 250.f, 1.f);
}
