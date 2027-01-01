// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rain of a place (env/RainField.h): the mean of a country is what its weather asks for, a shower stands under the
// cloud the sky shows, moves with it, and comes to the eye over seconds.
#include "xrEngine/stdafx.h"

#include "xrEngine/env/RainField.h"
#include "xrEngine/env/Weather.h"

#include "../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_rain_field.h"

#include "check.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace
{
std::string shader(const std::string& name)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

env::RainFrame showers(float asked)
{
    env::RainFrame rain;
    rain.clouds = 1.f;
    rain.Ask(asked);
    return rain;
}

// The shares of a sky of a hundred and sixty thousand clouds, half a cloud apart.
xr_vector<float> sky()
{
    constexpr int side = 800;
    xr_vector<float> shares;
    shares.reserve(size_t(side) * side);
    for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x)
            shares.push_back(da_rain_quantile(da_cloud_noise(float(x) * 0.5f + 0.17f, float(z) * 0.5f + 0.31f)));
    return shares;
}
} // namespace

TEST(rain_field, sky_and_rain_share_their_clouds)
{
    CHECK(shader("da_clouds.h").find("da_cloud_noise(") != std::string::npos);
    CHECK(shader("da_clouds.h").find("DA_CLOUD_CELL") != std::string::npos);
    CHECK(shader("da_haze.cs").find("da_rain_share(") != std::string::npos);
}

TEST(rain_field, a_share_is_the_part_of_the_sky_with_less_cloud)
{
    xr_vector<float> shares = sky();
    std::sort(shares.begin(), shares.end());
    float worst = 0.f;
    for (size_t i = 0; i < shares.size(); i += 101)
        worst = std::max(worst, std::fabs(shares[i] - float(i) / float(shares.size())));
    CHECK(worst < 0.02f, "%.4f", worst);
}

TEST(rain_field, mean_of_a_country_is_what_its_weather_asks)
{
    const xr_vector<float> shares = sky();
    for (const float asked : {0.05f, 0.1f, 0.2f, 0.3f, 0.4f, 0.45f, 0.5f, 0.8f, 1.f})
    {
        const env::RainFrame rain = showers(asked);
        double sum = 0.;
        size_t dry = 0;
        for (const float share : shares)
        {
            const float falls = rain.FromClouds(share);
            sum += falls;
            dry += falls <= 0.f;
        }
        CHECK_NEAR(sum / double(shares.size()), asked, asked * 0.03f, "asked %.2f", asked);
        // A light rain leaves dry ground between its showers, a heavy one none.
        const float part = float(dry) / float(shares.size());
        CHECK(asked <= 0.5f ? part > 0.05f : asked >= 0.7f && part < 0.01f, "asked %.2f, dry %.2f", asked, part);
    }
}

TEST(rain_field, a_heavier_weather_rains_nowhere_less)
{
    for (float share = 0.f; share <= 1.f; share += 0.01f)
    {
        float before = 0.f;
        for (float asked = 0.01f; asked <= 1.f; asked += 0.01f)
        {
            const float falls = showers(asked).FromClouds(share);
            CHECK(falls >= before - 1e-4f && falls <= 1.f + 1e-4f, "share %.2f, asked %.2f", share, asked);
            before = falls;
        }
    }
}

TEST(rain_field, without_clouds_and_at_its_heaviest_it_falls_everywhere)
{
    tests::Random random{7};
    env::RainFrame clear = showers(0.2f);
    clear.clouds = 0.f;
    const env::RainFrame heavy = showers(1.f);
    CHECK(!clear.HasGaps() && !heavy.HasGaps() && !showers(0.f).HasGaps() && showers(0.2f).HasGaps());
    for (int i = 0; i < 200; ++i)
    {
        const Fvector place{random(-5000.f, 5000.f), 0.f, random(-5000.f, 5000.f)};
        CHECK_NEAR(clear.At(place), 0.2f, 1e-6f);
        CHECK_NEAR(heavy.At(place), 1.f, 1e-6f);
        // The law comes to the same where it is not asked: nothing jumps as a weather grows heavier.
        CHECK_NEAR(showers(0.999f).FromClouds(random(0.f, 1.f)), 1.f, 5e-3f);
    }
}

TEST(rain_field, a_storm_comes_from_where_its_front_comes_from)
{
    env::RainFrame rain;
    rain.Ask(0.f);
    rain.eye = {100.f, -200.f};
    rain.front.way = {1.f, 0.f};
    rain.front.rain[8] = 0.8f;
    CHECK_NEAR(rain.At({100.f, 0.f, -200.f}), 0.8f, 1e-6f);
    CHECK(rain.At({100.f + env::FrontFrame::Reach(), 0.f, -200.f}) == 0.f);

    rain.front.rain.fill(0.f);
    std::fill_n(rain.front.rain.begin(), 4, 1.f);
    CHECK_NEAR(rain.At({100.f - 5500.f, 0.f, -200.f}), 1.f, 1e-6f);
    CHECK(rain.At({100.f, 0.f, -200.f}) == 0.f);
    // Beyond the ends of the front goes what is at them.
    CHECK_NEAR(rain.At({-90000.f, 0.f, 0.f}), 1.f, 1e-6f);
}

TEST(rain_field, showers_go_with_the_deck)
{
    tests::Random random{17};
    env::RainFrame rain = showers(0.25f), later = rain;
    later.drift = {900.f, -350.f};
    for (int i = 0; i < 500; ++i)
    {
        const Fvector place{random(-3000.f, 3000.f), 0.f, random(-3000.f, 3000.f)};
        CHECK_NEAR(later.At({place.x + 900.f, 0.f, place.z - 350.f}), rain.At(place), 2e-3f);
    }
}

TEST(rain_field, map_says_what_the_clouds_say)
{
    tests::Random random{29};
    env::RainFrame rain = showers(0.25f);
    rain.drift = {123456.f, -7890.f};
    const Fvector2 eye{420.f, -610.f};
    env::RainMap map;
    map.Fill(env::RainMap::CornerAbout(eye, rain.drift));
    // The eye is in the middle of it.
    CHECK_NEAR(map.corner.x + 0.5f * env::RainMap::extent, eye.x - rain.drift.x, env::RainMap::texel);
    CHECK_NEAR(map.corner.y + 0.5f * env::RainMap::extent, eye.y - rain.drift.y, env::RainMap::texel);

    double sum = 0.;
    constexpr int count = 4000;
    for (int i = 0; i < count; ++i)
    {
        const float x = eye.x + random(-3500.f, 3500.f), z = eye.y + random(-3500.f, 3500.f);
        const float exact = rain.At({x, 0.f, z}), read = rain.At(x, z, map);
        CHECK_NEAR(read, exact, 0.1f);
        sum += std::fabs(read - exact);
    }
    CHECK(sum / count < 0.01, "%.4f", sum / count);
}

TEST(rain_field, it_comes_and_goes_over_seconds)
{
    // The weather reads the game's settings: here there are none.
    IReader nothing(const_cast<char*>(""), 0);
    CInifile settings(&nothing);
    const CInifile* const settings_before = std::exchange(pSettingsGrizzly, &settings);
    CEnvDescriptorMixer weather;
    pSettingsGrizzly = settings_before;
    weather.own_rain = 1.f;
    weather.clouds_color.w = 1.f;
    env::RainField field;
    constexpr float frame = 1.f / 60.f;
    const auto now = [&](bool at_once) { field.Update(weather, {}, {}, true, frame, at_once); return field.State().here; };

    // The first moments of a level take it as it is.
    CHECK_NEAR(now(true), 1.f, 1e-6f);
    weather.own_rain = 0.f;
    float before = 1.f;
    int frames = 0;
    for (; before > 0.f && frames < 2000; ++frames)
    {
        const float here = now(false);
        CHECK(here <= before + 1e-5f && before - here <= frame / 4.f + 1e-5f);
        before = here;
    }
    CHECK(frames > 60 && frames < 1000, "%d frames", frames);

    // Under the ground there are no clouds to say where it falls.
    weather.own_rain = 0.2f;
    field.Update(weather, {}, {}, false, frame, true);
    CHECK(!field.State().HasGaps());
    CHECK_NEAR(field.State().here, 0.2f, 1e-6f);
}
