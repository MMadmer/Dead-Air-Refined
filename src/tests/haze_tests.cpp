// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The haze of the frame (da_haze.h): how far its thin part goes by the lit air, and the volume's size in the two languages.
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/da_haze.h"

#include "check.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

using namespace xray::render;

namespace
{
std::string shader(const std::string& name)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

env::WeatherFrame evening()
{
    env::WeatherFrame weather;
    weather.sun_color = {0.8f, 0.5f, 0.3f};
    weather.sky_sun.painted = {0.4f, 0.1f};
    weather.weight = 0.25f;
    return weather;
}
} // namespace

TEST(haze, sun_comes_past_the_clouds)
{
    const env::WeatherFrame weather = evening();
    const Fvector4 clear = da_haze_sun(weather, 1.f, true);
    CHECK_NEAR(clear.x, 0.8f, 1e-6f);
    CHECK_NEAR(clear.y, 0.5f, 1e-6f);
    CHECK_NEAR(clear.z, 0.3f, 1e-6f);
    CHECK_NEAR(clear.w, 1.f, 1e-6f);

    // An overcast takes the sun and not the light of the sky.
    const Fvector4 overcast = da_haze_sun(weather, 0.f, true);
    CHECK_NEAR(overcast.x + overcast.y + overcast.z, 0.f, 1e-6f);
    CHECK_NEAR(overcast.w, 1.f, 1e-6f);
}

TEST(haze, keeps_its_colour_where_the_sun_is_not_known)
{
    // The sun of the levels whose sun does not move, of a night and of a weather effect.
    env::WeatherFrame weather = evening();
    weather.sky_sun = {};
    CHECK(da_haze_sun(weather, 1.f, true).w == 0.f);
    // Under the ground, whatever the weather says.
    CHECK(da_haze_sun(evening(), 1.f, false).w == 0.f);
}

TEST(haze, goes_over_with_the_sky_of_the_weather)
{
    env::WeatherFrame weather = evening();
    weather.sky_sun.painted = {std::nullopt, 0.1f}; // from a night to a day
    for (const float weight : {0.f, 0.25f, 0.5f, 1.f})
    {
        weather.weight = weight;
        CHECK_NEAR(da_haze_sun(weather, 1.f, true).w, weight, 1e-6f);
    }
    weather.sky_sun.painted = {0.1f, std::nullopt}; // and back
    weather.weight = 0.75f;
    CHECK_NEAR(da_haze_sun(weather, 1.f, true).w, 0.25f, 1e-6f);
}

TEST(haze, volume_is_one_size_in_both_languages)
{
    const std::string header = shader("da_fog_common.h");
    const std::string name = "#define DA_HAZE_SIZE\tfloat3(";
    const size_t at = header.find(name);
    CHECK(at != std::string::npos);
    if (at == std::string::npos)
        return;
    const char* text = header.c_str() + at + name.size();
    for (const u32 cells : da_haze_size)
    {
        char* end = nullptr;
        CHECK_NEAR(std::strtof(text, &end), float(cells), 0.f);
        text = end + std::strspn(end, "f, ");
    }
}

TEST(haze, every_pass_takes_it_from_the_volume)
{
    for (const char* name : {"combine_1.ps", "water.ps", "model_env_lq.ps", "da_effect_volume.ps", "da_rain.ps", "da_rain_flake.ps",
             "da_rain_splash.ps", "da_puddle_refl.ps"})
    {
        const std::string source = shader(name);
        CHECK(source.find("da_haze_at(") != std::string::npos, "%s", name);
        CHECK(source.find("da_fog_height(") == std::string::npos, "%s", name);
    }
    CHECK(shader("particle.ps").find("da_haze_at_pixel(") != std::string::npos);
}
