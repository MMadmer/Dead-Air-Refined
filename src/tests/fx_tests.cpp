// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Lights the objects carry: colour tracks keep the author's colours on every frame and are smooth between them, and a
// fixture shows what it was last told, whatever it was before.
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrEngine/device.h"
#include "xrGame/light_fixture.h"

namespace
{
// The colour of a whole frame as the engine of 1.6 found it: a walk over the keys.
u32 color_of_keys(const CLAItem::KeyMap& keys, int frame)
{
    if (const auto key = keys.find(frame); key != keys.end())
        return key->second;
    const auto next = keys.upper_bound(frame);
    const auto from = std::prev(next);
    if (next == keys.end())
        return from->second;
    return Fcolor().lerp(from->second, next->second, float(frame - from->first) / float(next->first - from->first)).get();
}

void check_frames(const CLAItem& item, float fps, u32 frames, const CLAItem::KeyMap& keys)
{
    CHECK(item.Frames() == frames, "%s", item.cName.c_str());
    for (u32 frame = 0; frame < frames; ++frame)
    {
        const u32 expected = color_of_keys(keys, int(frame));
        for (const float cycle : {0.f, 1.f})
        {
            const u32 color = item.CalculateRGB((float(frame) + 0.001f) / fps + cycle * item.Length_sec());
            CHECK(color == expected, "%s: frame %u is %08x, not %08x", item.cName.c_str(), frame, color, expected);
        }
    }
}

struct TestLight final : IRender_Light
{
    bool active{}, volumetric{};
    Fvector position{};
    Fcolor color{};

    void set_type(LT) override {}
    void set_active(bool on) override { active = on; }
    bool get_active() override { return active; }
    void set_shadow(bool) override {}
    void set_volumetric(bool on) override { volumetric = on; }
    void set_volumetric_quality(float) override {}
    void set_volumetric_intensity(float) override {}
    void set_volumetric_distance(float) override {}
    void set_position(const Fvector& p) override { position = p; }
    void set_rotation(const Fvector&, const Fvector&) override {}
    void set_cone(float) override {}
    void set_range(float) override {}
    void set_virtual_size(float) override {}
    void set_texture(pcstr) override {}
    void set_color(const Fcolor& c) override { color = c; }
    void set_color(float r, float g, float b) override { color.set(r, g, b, 1.f); }
    void set_hud_mode(bool) override {}
    bool get_hud_mode() override { return false; }
};

TestLight& give_light(LightFixture::Light& to)
{
    auto* light = xr_new<TestLight>();
    to.render = light;
    return *light;
}
} // namespace

TEST(fx, a_track_keeps_the_colours_of_its_frames)
{
    const CLAItem::KeyMap tracks[]{
        {{0, 0xff102030}},
        {{0, 0x00000000}, {5, 0xffffffff}, {9, 0x80402010}},
        {{0, 0xffffffff}, {3, 0xffffffff}, {4, 0xff000000}, {5, 0xffffffff}, {14, 0xff203040}},
        {{-1, 0xff0000ff}, {7, 0xffff0000}},
    };
    for (const CLAItem::KeyMap& keys : tracks)
    {
        CLAItem item;
        item.cName = "synthetic";
        item.Bake(15.f, 20, keys);
        check_frames(item, 15.f, 20, keys);
    }
}

TEST(fx, a_track_is_smooth_but_for_its_strobes)
{
    CLAItem item;
    item.Bake(10.f, 10, {{0, 0xff000000}, {4, 0xff505050}, {5, 0xffffffff}, {9, 0xff000000}});

    // half way from frame 1 to frame 2
    const float before = item.Calculate(0.1f).r, after = item.Calculate(0.2f).r;
    CHECK(before < after);
    CHECK_NEAR(item.Calculate(0.15f).r, (before + after) / 2.f, 0.001f);

    // keys on neighbouring frames: the first holds until the second
    CHECK_NEAR(item.Calculate(0.499f).r, 80.f / 255.f, 0.001f);
    CHECK_NEAR(item.Calculate(0.501f).r, 1.f, 0.01f);
    // the last frame holds until the cycle begins again
    CHECK_NEAR(item.Calculate(0.999f).r, 0.f, 0.001f);

    CHECK(item.CalculateShare(0.f) == 0xff000000);
    CHECK(item.CalculateShare(0.5f) == 0xffffffff);
    CHECK(item.CalculateShare(1.f) == 0xff000000);
}

TEST(fx, the_tracks_of_the_game_keep_their_colours)
{
    if (!tests::mount_game())
        return;
    LALib.OnCreate();
    string_path path;
    FS.update_path(path, "$game_data$", "lanims.xr");
    IReader* file = FS.r_open(path);
    CHECK(file);
    IReader* list = file->open_chunk(1);
    u32 count = 0;
    for (; IReader* chunk = list->open_chunk(count); ++count)
    {
        xr_string name;
        chunk->find_chunk(1);
        chunk->r_stringZ(name);
        const float fps = chunk->r_float();
        const u32 frames = chunk->r_u32();
        CLAItem::KeyMap keys;
        chunk->find_chunk(2);
        for (u32 i = chunk->r_u32(); i; --i)
        {
            const int frame = chunk->r_u32();
            keys[frame] = chunk->r_u32();
        }
        chunk->close();

        const CLAItem* item = LALib.FindItem(name.c_str());
        CHECK(item, "%s", name.c_str());
        check_frames(*item, fps, frames, keys);
    }
    CHECK(count > 50, "%u", count);
    list->close();
    FS.r_close(file);
    LALib.OnDestroy();
}

TEST(fx, a_fixture_shows_what_it_was_told)
{
    LightFixture fixture;
    fixture.set(true); // a fixture without lights stays dark
    CHECK(!fixture.burns());

    TestLight& main = give_light(fixture.main);
    fixture.set_color(Fcolor(0.5f, 0.25f, 1.f, 1.f));
    CHECK_NEAR(main.color.g, 0.25f, 0.001f);

    main.active = true;
    fixture.set(false);
    CHECK(!main.active && !fixture.burns());
    fixture.set(true);
    fixture.set(true);
    CHECK(main.active && fixture.burns());

    Fmatrix place;
    place.translate(1.f, 2.f, 3.f);
    fixture.place(place);
    CHECK_NEAR(main.position.y, 2.f, 0.001f);

    CLAItem track;
    track.Bake(10.f, 10, {{0, 0xff000000}, {9, 0xffffffff}});
    fixture.set_color(&track, 2.f);
    LightFixture another;
    TestLight& other = give_light(another.main);
    another.set_color(&track, 1.f);
    another.set(true);

    const float time = std::exchange(Device.fTimeGlobal, 0.45f);
    LightFixture::update_all();
    CHECK_NEAR(main.color.r, 1.f, 0.01f);
    CHECK_NEAR(other.color.r, 0.5f, 0.01f);
    CHECK_NEAR(main.color.a, 1.f, 0.001f);

    // what does not burn is left alone
    fixture.set(false);
    Device.fTimeGlobal = 0.1f;
    LightFixture::update_all();
    CHECK_NEAR(main.color.r, 1.f, 0.01f);
    CHECK_NEAR(other.color.r, 0.11f, 0.01f);
    Device.fTimeGlobal = time;
}

// Without a console the lighting quality is the highest.
TEST(fx, an_ambient_light_takes_its_share_from_the_main_one)
{
    LightFixture fixture;
    TestLight& main = give_light(fixture.main);
    TestLight& ambient = give_light(fixture.ambient);
    fixture.set_color(Fcolor(1.f, 1.f, 1.f, 1.f));
    CHECK_NEAR(main.color.r, 1.f, 0.001f);
    fixture.set_bounce(0.2f);
    CHECK_NEAR(main.color.r, 0.2f, 0.001f);
    fixture.set_volumetric(true);
    fixture.set(true);
    CHECK(main.active && main.volumetric && ambient.active);
    fixture.set(false);
    CHECK(!main.active && !ambient.active);
}
