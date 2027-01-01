// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The wind on the way of a sound (xrSound/SoundAcoustics.h, SoundPath.h): what it brings and what it takes by the
// distance, the heading and the strength, and how much of a way lies in it. What is heard of it are the scenes wind*.ltx.

#include "xrCore/xrCore.h"

#include "check.h"

#include "xrCDB/xrCDB.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundGeometry.h"
#include "xrSound/SoundPath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace
{
constexpr SoundWind::Way OPEN{ .share = 1.f };

SoundWind wind_of(const Fvector& velocity)
{
    SoundWind wind;
    wind.tell(velocity);
    wind.follow(1e3f);
    return wind;
}

std::array<float, 3> bands(const SoundBands& b) { return { b.low, b.mid, b.high }; }

bool nothing(const SoundBands& b) { return b.low == 0.f && b.mid == 0.f && b.high == 0.f; }

float largest_difference(const SoundBands& a, const SoundBands& b)
{
    return std::max({ std::abs(a.low - b.low), std::abs(a.mid - b.mid), std::abs(a.high - b.high) });
}

// Ground two metres under the line the sounds are on, along z, and a roof over a part of it.
struct Strip
{
    CDB::MODEL model;
    SoundGeometry geometry;

    Strip(float roof_from, float roof_to)
    {
        CDB::Collector faces;
        const auto sheet = [&faces](float y, float from, float to) {
            const Fvector a{ -30.f, y, from }, b{ -30.f, y, to }, c{ 30.f, y, to }, d{ 30.f, y, from };
            // Both sides of it.
            faces.add_face_packed_D(a, b, c, 0);
            faces.add_face_packed_D(a, c, d, 0);
            faces.add_face_packed_D(c, b, a, 0);
            faces.add_face_packed_D(d, c, a, 0);
        };
        sheet(-2.f, -100.f, 1000.f);
        if (roof_to > roof_from)
            sheet(4.f, roof_from, roof_to);
        model.build(faces.getV(), u32(faces.getVS()), faces.getT(), u32(faces.getTS()));
        geometry.set_walls(&model);
    }
};

SoundWind::Way way_of(SoundPath& path, const SoundGeometry& geometry, const SoundPath::Ends& ends, u32 looks = 1)
{
    for (u32 i = 0; i < looks; ++i)
        path.look(geometry, nullptr, ends, SoundPath::usual_tries());
    path.follow(10.f);
    return path.in_the_wind();
}
} // namespace

TEST(sound_wind, still_air_changes_nothing)
{
    const SoundWind never_told{}, still = wind_of({ 0.f, 0.f, 0.f }), hardly = wind_of({ .2f, 0.f, .2f });
    for (const SoundWind* wind : { &never_told, &still, &hardly })
    {
        CHECK(!wind->blows());
        for (const float distance : { 1.f, 60.f, 400.f, 3000.f })
            CHECK(nothing(wind->loss({ 0.f, 0.f, distance }, OPEN)));
    }
    // Across the way it changes nothing either, however hard it blows.
    CHECK(nothing(wind_of({ 25.f, 0.f, 0.f }).loss({ 0.f, 0.f, 400.f }, OPEN)));
}

TEST(sound_wind, it_brings_what_comes_with_it_and_takes_more_of_what_comes_against_it)
{
    const SoundWind wind = wind_of({ 0.f, 0.f, 6.f });
    const auto with = bands(wind.loss({ 0.f, 0.f, 400.f }, OPEN));
    const auto against = bands(wind.loss({ 0.f, 0.f, -400.f }, OPEN));
    for (size_t band = 0; band < 3; ++band)
    {
        CHECK(with[band] < 0.f && against[band] > 0.f);
        CHECK(against[band] > -with[band], "%.2f, %.2f", against[band], with[band]);
        if (band)
            CHECK(with[band] < with[band - 1] && against[band] > against[band - 1]);
    }
}

TEST(sound_wind, it_goes_by_the_angle_between_the_two_alone)
{
    const SoundWind there = wind_of({ 3.f, 0.f, 4.f }), back = wind_of({ -3.f, 0.f, -4.f }), aside = wind_of({ 4.f, 0.f, -3.f });
    for (const Fvector& line : { Fvector{ 0.f, 0.f, 300.f }, Fvector{ 210.f, 0.f, -90.f }, Fvector{ -100.f, 5.f, 60.f } })
    {
        const SoundBands loss = there.loss(line, OPEN);
        CHECK_NEAR(largest_difference(loss, back.loss(Fvector(line).mul(-1.f), OPEN)), 0.f, 1e-4f);
        // The same turned by a quarter.
        CHECK_NEAR(largest_difference(loss, aside.loss({ line.z, line.y, -line.x }, OPEN)), 0.f, 1e-4f);
    }
}

TEST(sound_wind, it_has_its_bounds)
{
    const SoundWind storm = wind_of({ 0.f, 0.f, 60.f });
    const auto with = bands(storm.loss({ 0.f, 0.f, 1e5f }, OPEN)), against = bands(storm.loss({ 0.f, 0.f, -1e5f }, OPEN));
    constexpr std::array<float, 3> BROUGHT{ 3.f, 4.f, 5.f }, TAKEN{ 6.f, 10.f, 12.f };
    for (size_t band = 0; band < 3; ++band)
    {
        CHECK(-with[band] <= BROUGHT[band] && against[band] <= TAKEN[band]);
        CHECK_NEAR(-with[band], BROUGHT[band], .02f);
        CHECK_NEAR(against[band], TAKEN[band], .02f);
    }
    CHECK(SoundTone(storm.loss({ 0.f, 0.f, 1e5f }, OPEN)).gain < g_sound_wind->loudest);
}

TEST(sound_wind, it_grows_with_the_distance_from_nothing_at_fifty_metres)
{
    CHECK(g_sound_wind->nearest() == 50.f);
    for (const float speed : { 1.f, 5.f, 20.f })
        for (const float way : { 1.f, -1.f })
        {
            const SoundWind wind = wind_of({ 0.f, 0.f, speed * way });
            SoundBands last;
            float carried = 0.f;
            for (float distance = 1.f; distance < 3000.f; distance += .5f)
            {
                const SoundBands loss = wind.loss({ 0.f, 0.f, distance }, OPEN);
                if (distance <= g_sound_wind->nearest())
                    CHECK(nothing(loss), "%.1f m", distance);
                // Ten of the first metres past it make two decibels in the highest band at the most.
                CHECK(largest_difference(loss, last) < .13f, "%.1f m", distance);
                CHECK(loss.low * way <= last.low * way && loss.mid * way <= last.mid * way &&
                        loss.high * way <= last.high * way, "%.1f m", distance);
                // However much farther a sound is heard for it, one that goes away comes nearer to its end.
                const float end = distance / SoundTone(loss).gain;
                CHECK(way < 0.f || end > carried, "%.1f m", distance);
                carried = end;
                last = loss;
            }
        }
}

TEST(sound_wind, it_turns_without_a_jump)
{
    SoundBands last = wind_of({ 0.f, 0.f, 10.f }).loss({ 0.f, 0.f, 1000.f }, OPEN);
    for (int i = 1; i <= 3600; ++i)
    {
        const float turn = deg2rad(float(i) * .1f);
        const SoundBands loss =
            wind_of({ 10.f * std::sin(turn), 0.f, 10.f * std::cos(turn) }).loss({ 0.f, 0.f, 1000.f }, OPEN);
        CHECK(largest_difference(loss, last) < .2f, "%.1f degrees", float(i) * .1f);
        last = loss;
    }
}

// The wind of the game leaps by nothing like this: even so no frame hears a step.
TEST(sound_wind, a_gust_comes_and_goes_smoothly)
{
    constexpr float FRAME = 1.f / 60.f;
    const Fvector line{ 0.f, 0.f, -400.f };
    SoundWind wind;
    float last = 0.f;
    for (const float speed : { 12.f, 0.f })
    {
        wind.tell({ 0.f, 0.f, speed });
        for (float passed = 0.f; passed < 40.f; passed += FRAME)
        {
            wind.follow(FRAME);
            const float now = wind.loss(line, OPEN).mid;
            CHECK(speed > 0.f ? now >= last - 1e-4f : now <= last + 1e-4f);
            CHECK(std::abs(now - last) < .5f, "%.2f after %.2f s", now - last, passed);
            last = now;
        }
        CHECK_NEAR(last, wind_of({ 0.f, 0.f, speed }).loss(line, OPEN).mid, .01f);
    }
}

TEST(sound_wind, only_what_lies_low_under_the_sky_is_in_it)
{
    const SoundWind wind = wind_of({ 0.f, 0.f, -8.f });
    const Fvector line{ 0.f, 0.f, 400.f };
    const auto taken = [&](float share, float height) { return wind.loss(line, { share, height }).mid; };
    CHECK(taken(0.f, 0.f) == 0.f);
    CHECK(taken(.12f, 0.f) == 0.f);
    CHECK_NEAR(taken(.5f, 0.f), wind.loss({ 0.f, 0.f, 200.f }, OPEN).mid, 1e-4f);
    CHECK(taken(.5f, 0.f) < taken(1.f, 0.f));
    // A way is as low as it can be up to the height the ends of one have that goes from man to man.
    CHECK(taken(1.f, 0.f) == taken(1.f, g_sound_wind->height));
    CHECK(taken(1.f, 6.f) < taken(1.f, g_sound_wind->height) && taken(1.f, 6.f) > 0.f);
    CHECK(taken(1.f, 20.f) == 0.f);
}

TEST(sound_wind, a_way_knows_what_is_over_it)
{
    const Strip open(0.f, 0.f), half(-1.f, 100.f), covered(-1.f, 201.f);
    CHECK(open.geometry.has_sky() && half.geometry.has_sky() && covered.geometry.has_sky());
    const SoundPath::Ends ends{ .source = { 0.f, 0.f, 200.f }, .size = .1f, .wind = true };

    SoundPath in_the_open(1), under_a_half(2), under_a_roof(3);
    CHECK(!in_the_open.in_the_wind_known());
    const SoundWind::Way whole = way_of(in_the_open, open.geometry, ends);
    CHECK(in_the_open.in_the_wind_known());
    CHECK_NEAR(whole.share, 1.f, 1e-5f);
    CHECK_NEAR(whole.height, 2.f, .01f);
    const SoundWind::Way part = way_of(under_a_half, half.geometry, ends);
    CHECK_NEAR(part.share, .5f, 1e-5f);
    CHECK_NEAR(part.height, 2.f, .01f);
    CHECK_NEAR(way_of(under_a_roof, covered.geometry, ends).share, 0.f, 1e-5f);

    // What has come out from under the roof is in it a little more with every look.
    const SoundPath::Ends outside{ { 0.f, 0.f, 300.f }, { 0.f, 0.f, 500.f }, .1f, true };
    const float at_first = way_of(under_a_roof, covered.geometry, outside).share;
    CHECK(at_first > 0.f && at_first < .2f, "%.2f", at_first);
    CHECK_NEAR(way_of(under_a_roof, covered.geometry, outside, 8).share, 1.f, 1e-5f);

    // Out of the wind nothing is asked and nothing is known.
    SoundPath::Ends still = outside;
    still.wind = false;
    CHECK_NEAR(way_of(under_a_roof, covered.geometry, still).share, 0.f, 1e-5f);
    CHECK(!under_a_roof.in_the_wind_known());

    // High over the ground, and where there is no sky.
    SoundPath from_above(4), underground(5);
    const SoundPath::Ends flying{ .source = { 0.f, 80.f, 200.f }, .size = .1f, .wind = true };
    CHECK_NEAR(way_of(from_above, open.geometry, flying).height, 39.f, .1f);
    SoundObstacle box;
    box.box.m_rotate.identity();
    box.box.m_translate = { 0.f, 0.f, 100.f };
    box.box.m_halfsize = { 3.f, 3.f, 1.f };
    SoundGeometry cellar;
    cellar.set_obstacles(std::span(&box, 1), {}, 1000.f);
    CHECK(way_of(underground, cellar, ends).share == 0.f);
    CHECK(underground.in_the_wind_known());
}

// Asking what is over a way changes nothing of what is found on it.
TEST(sound_wind, walls_and_corners_are_as_without_it)
{
    Strip open(0.f, 0.f);
    SoundObstacle box;
    box.box.m_rotate.identity();
    box.box.m_translate = { 0.f, 0.f, 100.f };
    box.box.m_halfsize = { 3.f, 3.f, 1.f };
    open.geometry.set_obstacles(std::span(&box, 1), {}, 1000.f);
    SoundPath with(7), without(7);
    SoundPath::Ends ends{ .source = { 0.f, 0.f, 200.f }, .size = 1.f, .wind = true };
    for (int i = 0; i < 20; ++i)
    {
        ends.wind = true;
        with.look(open.geometry, nullptr, ends, i ? SoundPath::usual_tries() : SoundPath::first_tries());
        with.follow(.05f);
        ends.wind = false;
        without.look(open.geometry, nullptr, ends, i ? SoundPath::usual_tries() : SoundPath::first_tries());
        without.follow(.05f);
        CHECK(largest_difference(with.loss(), without.loss()) == 0.f);
        CHECK(with.direction({ 0.f, 0.f, 1.f }).distance_to(without.direction({ 0.f, 0.f, 1.f })) == 0.f);
    }
    CHECK(with.loss().mid > 0.f);
}
