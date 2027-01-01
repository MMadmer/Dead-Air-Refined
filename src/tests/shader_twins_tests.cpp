// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The laws the engine and the shaders both compute by: the engine's are held to the numbers the texts of the shaders state -
// the sea's slope, the puddles, the ice, the grid of lights, the highlights of an HDR picture.
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Backend/DisplayOutput.h"
#include "Layers/Vulkan/Deferred/da_light_grid_math.h"
#include "xrCore/Math/LatticeNoise.h"
#include "xrEngine/env/Water.h"

#include "check.h"
#include "shader_text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

using tests::number_of;
using tests::numbers_after;
using tests::shader_text;
namespace law = env::water_law;

namespace
{
float unit(float x) { return std::clamp(x, 0.f, 1.f); }
float smooth(float from, float to, float x)
{
    const float t = unit((x - from) / (to - from));
    return t * t * (3.f - 2.f * t);
}

// A text from the last place that has these words: the body of a function, past its declaration.
std::string text_from(const std::string& text, const char* words)
{
    const size_t at = text.rfind(words);
    CHECK(at != std::string::npos, "%s", words);
    return at == std::string::npos ? std::string{} : text.substr(at + std::strlen(words));
}
} // namespace

TEST(shader_twins, the_slope_of_the_sea)
{
    const std::string text = text_from(shader_text("da_water_common.h"), "float da_w_mss(");
    const float calm = numbers_after(text, "max(ms * gust -", 1)[0];
    const auto clean = numbers_after(text, "const float clean =", 2);
    const auto whole = numbers_after(text, "return", 2); // what a calm keeps, and where the law is whole
    for (const float wind : {0.f, 0.3f, 0.6f, 1.2f, 4.f, 12.f})
    {
        const float u = std::max(wind - calm, 0.f);
        CHECK_NEAR(law::mean_square_slope(wind), whole[0] + (clean[0] + clean[1] * u) * std::min(u, whole[1]), 1e-7f, "%f m/s", wind);
    }
}

TEST(shader_twins, the_puddles)
{
    const std::string text = shader_text("da_puddles.h");
    CHECK_NEAR(number_of(text, "DA_PUDDLE_FILL_MAX"), env::WaterMap::fill_depth, 1e-6f);
    CHECK_NEAR(number_of(text, "DA_PUDDLE_FILL_GAIN"), law::puddle_fill_gain, 1e-6f);
    CHECK_NEAR(number_of(text, "DA_PUDDLE_SUBMERGED"), law::puddle_submerged, 1e-6f);

    const auto noise = numbers_after(text, "float n =", 4);
    const auto slope = numbers_after(text, "const float slope = saturate((abs(gn_w.y)", 2);
    const auto least = numbers_after(text, "const float thr = lerp(", 4);
    const auto edge = numbers_after(text, "float puddles = max(smoothstep(", 2);
    env::WaterFrame frame;
    for (const float x : {-310.7f, 0.2f, 55.5f})
    {
        const float z = 1.7f * x + 3.f;
        const float wide = law::puddle_noise(x * noise[0], z * noise[0]), ragged = law::puddle_noise(x * noise[2], z * noise[2]);
        const float relief = wide * noise[1] + ragged * noise[3];
        CHECK_NEAR(law::puddle_relief(x, z), relief, 1e-6f);
        for (const float size : {0.3f, 0.8f, 1.f})
            for (const float wet : {0.4f, 1.f})
                for (const float up : {1.f, 0.9f, 0.7f, 0.5f})
                {
                    const float threshold = least[0] + (least[1] - least[0]) * size + (least[2] - wet) * least[3];
                    const float leaves = unit((up - slope[0]) * slope[1]);
                    CHECK_NEAR(law::puddle_slope(up), leaves, 1e-5f);
                    const float share = smooth(edge[0], edge[1], relief - threshold) * wet;
                    CHECK_NEAR(law::puddle_share(relief, wet, size), share, 1e-4f);
                    frame.puddle_size = size;
                    CHECK_NEAR(frame.PuddleAt({x, 0.f, z}, up, wet), share * leaves, 1e-4f);
                }
    }
}

TEST(shader_twins, the_ice)
{
    const std::string text = shader_text("da_snow_ice.h");
    for (const char* line : {"uint(c.x) * 0x8da6b343u ^ uint(c.y) * 0xd8163841u;", "v ^= v >> 15;", "v *= 0x2c1b3c6du;", "v ^= v >> 12;",
             "v *= 0x297a2d39u;", "float(v >> 8) * (1.0 / 16777216.0)"})
        CHECK(text.find(line) != std::string::npos, "%s", line);
    CHECK(lattice::bits(0, 0) == 0u);
    CHECK(lattice::bits(-3, 7) == 960308u, "%u", lattice::bits(-3, 7));
    CHECK(lattice::bits(120, -45) == 10851753u, "%u", lattice::bits(120, -45));

    const float lobe = numbers_after(text, "const float2 p = xz *", 1)[0];
    const auto corner = [](int x, int z) { return float(lattice::bits(x, z)) / 16777216.f; };
    const std::string cover = text_from(text, "float da_ice_cover_whole(");
    const float least = numbers_after(cover, "if (key <", 1)[0];
    const auto patches = numbers_after(cover, "saturate((k.x *", 2);
    const auto reach = numbers_after(cover, "key * (flowing ?", 2);
    const auto front = numbers_after(cover, "saturate((reach - shore +", 4);
    CHECK_NEAR(numbers_after(cover, "max(k.x, k.y) <", 1)[0], least, 1e-6f);
    for (const float x : {-207.f, 3.f, 91.4f})
    {
        const float noise = law::ice_noise(x, -x);
        CHECK_NEAR(noise, lattice::value_noise(x * lobe, -x * lobe, corner), 1e-6f);
        for (const float key : {0.01f, 0.03f, 0.3f, 0.7f, 1.f})
        {
            const Fvector4 keys{key, 0.5f * key, 0.f, 0.f};
            const float patchy = key < least ? 0.f : unit((key * patches[0] - noise) * patches[1]);
            CHECK_NEAR(law::ice_cover(keys, noise, false, false, 0.f), patchy, 1e-5f);
            for (const bool runs : {false, true})
                for (const float shore : {0.f, 6.f, 25.f})
                {
                    const float of_it = runs ? keys.y : keys.x;
                    const float stands = of_it * (runs ? reach[0] : reach[1]) - shore;
                    const float whole = of_it < least ? 0.f : unit((stands + front[0] * (noise * front[1] - front[2])) * front[3]);
                    CHECK_NEAR(law::ice_cover(keys, noise, true, runs, shore), whole, 1e-5f);
                }
        }
    }
}

TEST(shader_twins, the_grid_of_lights)
{
    using namespace xray::render::light_grid;
    const std::string text = shader_text("da_light_grid.h");
    constexpr std::pair<pcstr, u32> stated[] = {{"DA_GRID_X", kCellsX}, {"DA_GRID_Y", kCellsY}, {"DA_GRID_Z", kCellsZ}, {"DA_GRID_WORDS", kWords},
        {"DA_LIGHT_SPOT", kSpot}, {"DA_LIGHT_CARRIED", kCarried}, {"DA_LIGHT_BEAM", kBeam}, {"DA_LIGHT_BEAM_WIDE", kBeamWide},
        {"DA_LIGHT_SEEN", kSeen}, {"DA_LIGHT_CHANGED", kChanged}};
    for (const auto& [name, value] : stated)
        CHECK(number_of(text, name) == float(value), "%s is %u here", name, value);
    CHECK_NEAR(numbers_after(shader_text("da_light_grid.cs"), "const float radius =", 1)[0], kCellRadius, 1e-6f);
}

// The highlights begin on the screen at the slope the white of an HDR picture is reckoned by.
TEST(shader_twins, the_highlights)
{
    using namespace xray::render::display_output;
    const float slope = 0.5f / (WhiteTone(Kind::HDR10, {200.f, 400.f}) - 1.f);
    CHECK_NEAR(number_of(shader_text("da_output.h"), "DA_DISPLAY_JOIN"), slope, 1e-5f);
}
