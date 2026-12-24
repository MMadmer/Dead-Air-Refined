// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How near the camera comes while something loads: the pieces of a level (docs/dead-air/XMS_ARCHITECTURE.md 8.3,
// "Streaming") and the levels of the textures (docs/dead-air/VULKAN_RENDERER.md, "Texture streaming").
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Render/CameraApproach.h"

#include "check.h"

using xray::render::CameraApproach;

namespace
{
CameraApproach of_pieces() { return {0.25f, 5.f, 1.f}; }
CameraApproach of_textures() { return {0.02f, 2.f, 0.1f}; }

// Goes on for some seconds, looked at eight times each.
void go(CameraApproach& approach, Fvector& camera, u32& now, const Fvector& speed, float seconds)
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
    CameraApproach approach = of_pieces();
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
    CameraApproach approach = of_pieces();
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
    CameraApproach approach = of_pieces();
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
    CameraApproach approach = of_pieces();
    Fvector camera{};
    u32 now = 100000;
    approach.look(camera, now);
    go(approach, camera, now, {10.f, 0.f, 0.f}, 10.f);
    for (u32 piece = 0; piece < 60; ++piece)
        approach.came(now - 60000, now);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 250.f, 1.f);
}

// Frame by frame at two hundred of them a second, with a texture on the screen a fifth of a second after it was asked for.
TEST(pieces, a_texture_is_asked_for_by_the_way_until_it_comes)
{
    CameraApproach approach = of_textures();
    Fvector camera{};
    u32 now = 5000;
    approach.look(camera, now);
    CHECK(!approach.moves());
    for (u32 frame = 0; frame < 600; ++frame)
    {
        now += 5;
        camera.x += 0.1f;
        approach.look(camera, now);
        if (frame % 10 == 0)
            approach.came(now - 200, now);
    }
    // Twenty metres a second: four metres of way.
    CHECK(approach.moves());
    CHECK_NEAR(_sqrt(approach.nearest_square(Fvector().add(camera, {8.f, 0.f, 0.f}))), 4.f, 0.05f);
    CHECK_NEAR(_sqrt(approach.nearest_square(Fvector().add(camera, {-8.f, 0.f, 0.f}))), 8.f, 1e-2f);
    // What is reached before it comes needs all it has.
    CHECK_NEAR(approach.nearest_square(Fvector().add(camera, {2.f, 0.f, 0.f})), 0.f, 1e-3f);

    // Whoever has stopped asks for nothing ahead within a few seconds, and whoever is set down elsewhere at once.
    CameraApproach stopped = approach;
    for (u32 frame = 0; frame < 600; ++frame)
        stopped.look(camera, now + frame * 5);
    CHECK(!stopped.moves());
    camera.x += 900.f;
    approach.look(camera, now + 5);
    CHECK(!approach.moves());
}
