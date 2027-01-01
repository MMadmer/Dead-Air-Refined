// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Lights the objects carry: colour tracks keep the author's colours on every frame and are smooth between them, and a
// fixture shows what it was last told, whatever it was before. Contacts with surfaces: who gets a sound, dust, a mark.
// Debris: a body comes to rest on its side, stays out of what stands, and gives way to a man by its weight.
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrEngine/device.h"
#include "xrGame/object/debris_body.h"
#include "xrGame/object/light_fixture.h"
#include "xrGame/object/loose_things.h"
#include "xrGame/object/surface_fx.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <optional>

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

// Where a hand holds the light of the tests.
Fvector hand;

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

TEST(fx, a_fixture_stands_where_its_owner_says)
{
    LightFixture fixture;
    TestLight& light = give_light(fixture.main);
    fixture.follow([] { return Fmatrix().translate(hand); });
    hand.set(1.f, 2.f, 3.f);
    fixture.set(true);
    CHECK_NEAR(light.position.y, 2.f, 0.001f, "it is lit in its place");

    hand.set(1.f, 5.f, 3.f);
    fixture.set_offset({0.f, 0.5f, 0.f});
    LightFixture::update_all();
    CHECK_NEAR(light.position.y, 5.5f, 0.001f);

    fixture.set(false);
    hand.set(0.f, 0.f, 0.f);
    LightFixture::update_all();
    CHECK_NEAR(light.position.y, 5.5f, 0.001f, "one that is out is not asked for");
}

TEST(fx, a_flicker_lies_over_the_colour_track)
{
    CLAItem track;
    track.Bake(10.f, 10, {{0, 0xff000000}, {9, 0xffffffff}});
    LightFixture fixture;
    TestLight& light = give_light(fixture.main);
    fixture.set_color(&track, 1.f);
    fixture.set_tint(Fcolor(0.5f, 1.f, 0.f, 1.f));
    fixture.set(true);

    const float time = std::exchange(Device.fTimeGlobal, 0.45f);
    LightFixture::update_all();
    CHECK_NEAR(light.color.r, 0.25f, 0.01f);
    CHECK_NEAR(light.color.g, 0.5f, 0.01f);
    CHECK_NEAR(light.color.b, 0.f, 0.001f);

    // the track is taken off: this moment's colour stays, and the flicker goes on over it
    fixture.hold_color();
    Device.fTimeGlobal = 0.9f;
    fixture.set_tint(Fcolor(1.f, 1.f, 1.f, 1.f));
    LightFixture::update_all();
    CHECK_NEAR(light.color.r, 0.5f, 0.01f);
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

using Contact = SurfaceContact;

namespace
{
Contact contact_of(Contact::Kind kind, float power, float away = 0.f)
{
    Contact contact;
    contact.kind = kind;
    contact.power = power;
    contact.triangle = 1;
    contact.point.set(away, 0.f, 0.f);
    return contact;
}

// A material is its own flags here.
u32 same(u16 flags) { return flags; }
} // namespace

TEST(fx, a_contact_answers_by_its_power_and_its_surface)
{
    const auto at_hand = [](Contact::Kind kind, float power, u32 flags = 0)
    {
        return surface_fx::answer(contact_of(kind, power), flags, 1.f);
    };
    using Kind = Contact::Kind;

    // the powers of the engine of 1.6
    CHECK(!at_hand(Kind::Thing, 9.f).sound && at_hand(Kind::Thing, 11.f).sound);
    CHECK(!at_hand(Kind::Thing, 14.f).dust && at_hand(Kind::Thing, 16.f).dust);
    CHECK(!at_hand(Kind::Thing, 29.f).mark && at_hand(Kind::Thing, 31.f).mark);
    CHECK(!at_hand(Kind::Body, 19.f).sound && at_hand(Kind::Body, 21.f).sound);
    CHECK(!at_hand(Kind::Body, 59.f).dust && at_hand(Kind::Body, 61.f).dust);
    CHECK(!at_hand(Kind::Body, 99.f).mark && at_hand(Kind::Body, 101.f).mark);
    CHECK(at_hand(Kind::Step, 0.2f).sound && at_hand(Kind::Step, 0.2f).dust && !at_hand(Kind::Step, 1.f).mark);

    // a thing splashes from a quarter of the power, once at a place; a body does not
    const auto splash = at_hand(Kind::Thing, 4.f, SGameMtl::flLiquid | SGameMtl::flPassable);
    CHECK(splash.dust && splash.once && splash.own_voice && !splash.sound);
    CHECK(!at_hand(Kind::Body, 16.f, SGameMtl::flLiquid).dust);
    CHECK(!at_hand(Kind::Step, 1.f, SGameMtl::flLiquid).once);
    CHECK(at_hand(Kind::Step, 1.f, SGameMtl::flPassable).sound);

    // far away nothing but the marks and the rings, which have a reach of their own
    constexpr surface_fx::Rings rings{.reach = 100.f, .thing = 1.5f};
    const auto far_away = surface_fx::answer(contact_of(Kind::Thing, 200.f), 0, _sqr(71.f), rings);
    CHECK(!far_away.sound && !far_away.dust && far_away.mark && far_away.ring);
    CHECK(!surface_fx::answer(contact_of(Kind::Step, 1.f), 0, _sqr(201.f)).sound);
}

TEST(fx, a_ring_is_asked_for_only_where_water_answers)
{
    using Kind = Contact::Kind;
    constexpr surface_fx::Rings rings{.reach = 45.f, .thing = 1.5f};
    const auto ring = [&](Kind kind, float power, float away) {
        return surface_fx::answer(contact_of(kind, power), 0, _sqr(away), rings).ring;
    };
    CHECK(ring(Kind::Thing, 2.f, 44.f) && !ring(Kind::Thing, 2.f, 46.f));
    CHECK(!ring(Kind::Thing, 1.4f, 1.f) && ring(Kind::Step, 0.2f, 44.f) && !ring(Kind::Step, 0.2f, 46.f));
    CHECK(!ring(Kind::Body, 200.f, 1.f));
    // A soft touch beside the eye and one out of every reach ask for nothing at all.
    CHECK(!surface_fx::answer(contact_of(Kind::Thing, 1.f), 0, 1.f, rings).any());
    CHECK(!surface_fx::answer(contact_of(Kind::Thing, 25.f), 0, _sqr(71.f), rings).any());
}

// What lies goes before what still moves, the farthest first; of what moves the oldest.
TEST(fx, the_farthest_thing_that_rests_is_given_up_first)
{
    const auto of = [](std::initializer_list<std::optional<loose::Lying>> things) {
        return loose::to_give_up(u32(things.size()), [&](u32 i) { return things.begin()[i]; });
    };
    using loose::Lying;
    CHECK(of({Lying{false, 900.f, 1.f}, Lying{true, 4.f, 5.f}, Lying{true, 9.f, 6.f}, Lying{true, 1.f, 0.f}}) == 2);
    CHECK(of({Lying{false, 4.f, 3.f}, Lying{false, 900.f, 2.f}, Lying{false, 9.f, 4.f}}) == 1);
    CHECK(of({std::nullopt, Lying{false, 4.f, 3.f}, std::nullopt}) == 1);
    CHECK(of({std::nullopt, std::nullopt}) == u32(-1) && of({}) == u32(-1));
}

// A pile that falls in one frame takes the room of nothing that is nearer, and none of the steps'.
TEST(fx, of_too_many_contacts_the_nearest_stay_and_every_step)
{
    using surface_fx::Gathering;
    constexpr u32 count = Gathering::contacts_max * 3;
    const auto gathering = std::make_unique<Gathering>();
    std::vector<Contact> taken(Gathering::contacts_max);
    for (int frame = 0; frame < 2; ++frame)
    {
        for (u32 i = 0; i < count; ++i) // from far to near, and among the last a step
        {
            const float away = 0.01f * float(count - i);
            gathering->add(contact_of(Contact::Kind::Thing, 50.f, away), _sqr(away));
            if (i == count - 2)
                gathering->add(contact_of(Contact::Kind::Step, 1.f, 500.f), _sqr(500.f));
        }
        const Gathering::Taken got = gathering->take(taken.data());
        CHECK(taken[0].kind == Contact::Kind::Step);
        CHECK(got.contacts == 1 + Gathering::knocks_max, "%u", got.contacts);
        CHECK(got.left_out == count - Gathering::knocks_max, "%u", got.left_out);
        for (u32 i = 1; i < got.contacts; ++i)
            CHECK(taken[i].point.x <= 0.01f * float(Gathering::knocks_max) + 1e-3f, "%f", taken[i].point.x);
    }
    const Gathering::Taken nothing = gathering->take(taken.data());
    CHECK(!nothing.contacts && !nothing.left_out);
}

TEST(fx, the_nearest_contacts_come_first)
{
    constexpr u32 count = 200;
    Contact contacts[count];
    for (u32 i = 0; i < count; ++i) // far to near, a body of a creature every tenth
        contacts[i] = contact_of(i % 10 ? Contact::Kind::Thing : Contact::Kind::Body, 150.f, 60.f - 0.25f * float(i));
    surface_fx::Planned planned[count];
    const u32 total = surface_fx::plan(contacts, count, Fvector{}, &same, planned);
    CHECK(total == count, "%u", total);

    u32 sounds = 0, bodies = 0, marks = 0;
    float last = 0.f;
    for (u32 i = 0; i < total; ++i)
    {
        CHECK(planned[i].distance2 >= last);
        last = planned[i].distance2;
        const bool body = contacts[planned[i].contact].kind == Contact::Kind::Body;
        sounds += !body && planned[i].answer.sound;
        bodies += body && planned[i].answer.sound;
        marks += planned[i].answer.mark;
    }
    CHECK(planned[0].contact == count - 1 && planned[0].answer.sound);
    CHECK(sounds == 24, "%u", sounds);
    CHECK(bodies == 12, "%u", bodies);
    CHECK(marks == 20, "%u", marks);
}

TEST(fx, a_contact_that_asks_for_nothing_is_left_out)
{
    Contact contacts[]{contact_of(Contact::Kind::Body, 1.f), contact_of(Contact::Kind::Step, 1.f, 5.f)};
    surface_fx::Planned planned[2];
    CHECK(surface_fx::plan(contacts, 2, Fvector{}, &same, planned) == 1);
    CHECK(planned[0].contact == 1 && planned[0].answer.sound);
}

namespace
{
using debris::Body;
using debris::Plane;

constexpr float frame = 1.f / 60.f;
const Plane ground{Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 1.f, 0.f}, 0.6f};

Body tilted(const Fvector& half, float mass, float height)
{
    Fmatrix place;
    place.setXYZ(0.7f, 0.4f, -0.5f);
    place.c.set(0.f, height, 0.f);
    return Body(place, half, mass);
}

// Until it rests, but no longer than so many seconds; its deepest place under the plane on the way.
float settle(Body& body, const Plane* planes, u32 count, float seconds)
{
    float deepest = 0.f;
    for (float time = 0.f; time < seconds && !body.resting; time += frame)
    {
        body.step(frame, planes, count);
        deepest = _max(deepest, body.reach(planes->normal) - Fvector().sub(body.place.c, planes->point).dotproduct(planes->normal));
    }
    return deepest;
}
} // namespace

TEST(fx, debris_comes_to_rest_on_its_side)
{
    for (const Fvector& half : {Fvector{0.02f, 0.5f, 0.06f}, Fvector{0.2f, 0.2f, 0.2f}, Fvector{0.01f, 0.08f, 0.06f}, Fvector{0.3f, 0.02f, 0.3f}})
    {
        Body body = tilted(half, 3.f, 2.f);
        body.velocity.set(2.f, 1.f, -1.f);
        body.spin.set(5.f, -3.f, 4.f);
        const float deepest = settle(body, &ground, 1, 8.f);
        CHECK(body.resting, "%.2f %.2f %.2f", half.x, half.y, half.z);
        CHECK(deepest < 0.001f, "%f", deepest);
        CHECK(body.place.c.y < _max(half.x, _max(half.y, half.z)) + 0.01f);
        const Fmatrix& axes = body.place;
        const float flat = _max(_abs(axes.i.y), _max(_abs(axes.j.y), _abs(axes.k.y)));
        CHECK(flat > 0.99f, "%.2f %.2f %.2f: %f", half.x, half.y, half.z, flat);
        CHECK(fsimilar(axes.i.magnitude(), 1.f, 0.001f) && _abs(axes.i.dotproduct(axes.j)) < 0.001f);
    }
}

TEST(fx, debris_falls_as_far_as_it_says)
{
    constexpr float seconds = 0.3f;
    for (const float speed : {2.f, 0.f, -3.f})
    {
        Body body = tilted(Fvector{0.1f, 0.1f, 0.1f}, 1.f, 0.f);
        body.velocity.set(1.f, speed, 0.f);
        const float told = body.fall(seconds);
        for (float time = 0.f; time < seconds - 0.5f * frame; time += frame)
            body.step(frame, &ground, 0);
        // (One that flies up first comes down less.)
        const float fallen = -body.place.c.y;
        CHECK(fallen < told + 0.05f && (speed > 0.f || fallen > told - 0.05f), "%f: %f, %f", speed, fallen, told);
    }
}

TEST(fx, a_harder_knock_is_told)
{
    Body low = tilted(Fvector{0.1f, 0.1f, 0.1f}, 1.f, 0.4f), high = tilted(Fvector{0.1f, 0.1f, 0.1f}, 1.f, 3.f);
    const auto hardest = [](Body& body) {
        float speed = 0.f;
        while (!body.resting)
            speed = _max(speed, body.step(frame, &ground, 1).speed);
        return speed;
    };
    const float from_low = hardest(low), from_high = hardest(high);
    CHECK(from_low > 1.f && from_high > 2.f * from_low, "%f, %f", from_low, from_high);
}

TEST(fx, a_man_moves_a_board_and_not_a_wardrobe)
{
    const auto moved = [](float mass) {
        Body body(Fidentity, Fvector{0.2f, 0.1f, 0.2f}, mass);
        body.place.c.set(0.f, 0.1f, 0.f);
        Plane planes[2]{ground, ground};
        planes[1] = {Fvector{-0.2f, 0.1f, 0.f}, Fvector{1.f, 0.f, 0.f}, 0.2f, {}, Fvector{3.f, 0.f, 0.f}, 300.f * frame};
        for (u32 i = 0; i < 10; ++i)
        {
            body.step(frame, planes, 2);
            planes[1].point.x += 3.f * frame;
        }
        return body.place.c.x;
    };
    CHECK(moved(2.f) > 0.4f, "%f", moved(2.f));
    CHECK(moved(300.f) < 0.05f, "%f", moved(300.f));
}

TEST(fx, a_plane_at_one_end_leaves_the_other_alone)
{
    // a board whose left end lies on a table and whose middle does not
    Body body(Fidentity, Fvector{0.5f, 0.02f, 0.1f}, 2.f);
    body.place.c.set(0.f, 1.f, 0.f);
    const Plane table{Fvector{-0.4f, 0.98f, 0.f}, Fvector{0.f, 1.f, 0.f}, 0.6f, Fvector{-1.f, 0.f, 0.f}};
    for (u32 i = 0; i < 15; ++i)
        body.step(frame, &table, 1);
    CHECK(body.place.i.y < -0.05f, "%f", body.place.i.y);
    CHECK(body.place.c.y < 0.99f, "%f", body.place.c.y);
}

TEST(fx, a_blast_pushes_the_wider_side_harder)
{
    const Body board(Fidentity, Fvector{0.02f, 0.5f, 0.1f}, 2.f);
    CHECK(fsimilar(board.area(Fvector{1.f, 0.f, 0.f}), 0.2f, 0.001f));
    CHECK(fsimilar(board.area(Fvector{0.f, 0.f, 1.f}), 0.04f, 0.001f));
    CHECK(board.across().similar(Fvector{1.f, 0.f, 0.f}) && fsimilar(board.longest().magnitude(), 0.5f));
}
