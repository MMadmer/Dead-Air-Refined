// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Prints in soft ground: how each material gives, the list of what pressed it, how wet ground closes, and what the two
// languages have to agree on.
#include "Layers/Vulkan/Render/stdafx.h"

#include "Layers/Vulkan/Render/da_prints_land.h"
#include "Layers/Vulkan/Shader/gvk_shader.h"
#include "xrEngine/env/GroundPrints.h"

#include "check.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

using env::ground::Form;
using env::ground::Print;
using env::ground::Softness;
using env::ground::Softnesses;
using xray::render::prints::Land;

namespace
{
std::string shader_text(const std::string& name)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The number after `#define <name>`.
float number_of(const std::string& text, const std::string& name)
{
    const size_t at = text.find("#define " + name);
    CHECK(at != std::string::npos, "%s", name.c_str());
    return at == std::string::npos ? 0.f : std::strtof(text.c_str() + at + 8 + name.size(), nullptr);
}

// A man on one foot in the ground of a material.
Print step_in(const Softnesses& table, const pcstr material)
{
    const Softness softness = table.of(material);
    Print print;
    print.radius = 0.05f;
    print.dry = softness.dry;
    print.soaked = softness.soaked;
    print.slump = softness.slump;
    return print;
}

constexpr u32 home = 32768u | 32768u << 16;
} // namespace

TEST(ground_prints, the_words_of_a_material)
{
    CHECK(Softness::read("none") == Softness{});
    CHECK(!Softness::read("none")->gives());
    const auto two = Softness::read("0.01, 0.05");
    CHECK(two && two->gives());
    CHECK_NEAR(two->dry, 0.01f, 1e-6f);
    CHECK_NEAR(two->soaked, 0.05f, 1e-6f);
    CHECK_NEAR(two->slump, Softness{}.slump, 1e-6f);
    const auto three = Softness::read("0 , 0.02,0.7");
    CHECK(three);
    CHECK_NEAR(three->slump, 0.7f, 1e-6f);
    CHECK(!Softness::read(""));
    CHECK(!Softness::read("soft"));
    CHECK(!Softness::read("0.01"));
    // Nonsense does not reach the maps.
    CHECK_NEAR(Softness::read("-1, 7, 3")->dry, 0.f, 1e-6f);
    CHECK(Softness::read("-1, 7, 3")->soaked <= 0.5f && Softness::read("-1, 7, 3")->slump <= 1.f);
}

TEST(ground_prints, soft_ground_and_hard)
{
    const Softnesses table;
    for (const pcstr soft : {"materials\\earth", "earth", "EARTH", "materials/sand", "materials\\grass", "materials\\dirt", "mud", "swamp"})
        CHECK(table.of(soft).gives(), "%s", soft);
    for (const pcstr hard : {"materials\\concrete", "materials\\asphalt", "materials\\metal", "materials\\wood", "materials\\bricks",
             "materials\\water", "materials\\earthen", "", "materials\\"})
        CHECK(!table.of(hard).gives(), "%s", hard);
    CHECK(!table.of(nullptr).gives());
}

TEST(ground_prints, a_config_over_the_built_in_materials)
{
    std::string text = "[ground_prints]\nearth = none\nconcrete = 0.001, 0.002\nsand = many\nsnowfield = 0.01, 0.03, 0.9\n";
    IReader reader(text.data(), text.size());
    const CInifile config(&reader);
    Softnesses table;
    const Softness sand = table.of("sand");
    table.read(config);
    CHECK(!table.of("materials\\earth").gives());
    CHECK_NEAR(table.of("materials\\concrete").soaked, 0.002f, 1e-6f);
    CHECK_NEAR(table.of("snowfield").slump, 0.9f, 1e-6f);
    // A line that says nothing changes nothing.
    CHECK(table.of("sand") == sand);

    std::string other = "[somewhere_else]\nearth = none\n";
    IReader other_reader(other.data(), other.size());
    Softnesses untouched;
    untouched.read(CInifile(&other_reader));
    CHECK(untouched.of("earth").gives());
}

TEST(ground_prints, the_depth_follows_the_rain_and_the_frost)
{
    using namespace xray::render::prints;
    const Softnesses table;
    const Print earth = step_in(table, "materials\\earth");
    CHECK(earth.depth(0.f, 1.f) < k_seen);
    CHECK(earth.depth(1.f, 1.f) > 0.025f && earth.depth(1.f, 1.f) < 0.05f);
    CHECK(earth.depth(0.5f, 1.f) > earth.depth(0.2f, 1.f));
    CHECK_NEAR(earth.depth(1.f, 0.f), 0.f, 1e-6f);

    const Print sand = step_in(table, "materials\\sand");
    CHECK(sand.depth(0.f, 1.f) > 0.01f);
    CHECK(sand.wall(0.f) > 2.f * sand.wall(1.f));

    CHECK_NEAR(env::ground::thawed(10.f), 1.f, 1e-6f);
    CHECK_NEAR(env::ground::thawed(-10.f), 0.f, 1e-6f);
    CHECK(env::ground::thawed(-1.f) > 0.f && env::ground::thawed(-1.f) < 1.f);
}

TEST(ground_prints, a_heavier_load_goes_deeper)
{
    using env::ground::press_of;
    const float man = press_of(80.f, 0.029f);
    CHECK_NEAR(man, 1.f, 0.05f);
    CHECK(press_of(6.f, 0.01f) < man);
    CHECK(press_of(160.f, 0.029f) > man && press_of(160.f, 0.029f) < 2.f * man);
    // Neither a needle nor a feather leaves the table.
    CHECK(press_of(1000.f, 0.0001f) <= 2.f);
    CHECK(press_of(0.f, 1.f) > 0.f && press_of(1.f, 0.f) > 0.f);
}

TEST(ground_prints, a_list_for_a_frame)
{
    env::ground::forget();
    Print print;
    print.radius = 0.05f;
    print.form = Form::Boot;
    CHECK(env::ground::add(print));
    CHECK(env::ground::prints().empty());
    env::ground::publish();
    CHECK(env::ground::prints().size() == 1 && env::ground::prints()[0].form == Form::Boot);
    env::ground::publish();
    CHECK(env::ground::prints().empty());

    u32 taken = 0;
    while (taken < 100000 && env::ground::add(print))
        ++taken;
    CHECK(taken > 1000 && taken < 100000, "%u", taken);
    env::ground::publish();
    env::ground::add(print);
    env::ground::forget();
    CHECK(env::ground::prints().empty());
    env::ground::publish();
    CHECK(env::ground::prints().empty());
}

TEST(ground_prints, one_step_after_an_hour_or_many)
{
    using namespace xray::render::prints;
    CHECK_NEAR(left_after(k_half_life), 0.5f, 1e-4f);
    CHECK_NEAR(left_after(40.f) * left_after(80.f), left_after(120.f), 1e-5f);
    CHECK_NEAR(left_after(-1.f), 1.f, 1e-6f);
    CHECK(run_after(1e6f) < 1.f && run_after(0.f) == 0.f);

    // Soaked ground flows, dry ground hardly, frozen ground not at all.
    CHECK_NEAR(flow(1.f, 1.f), 1.f, 1e-6f);
    CHECK(flow(0.f, 1.f) > 0.f && flow(0.f, 1.f) < 0.05f);
    CHECK(flow(0.5f, 1.f) < 0.5f);
    CHECK(flow(1.f, 0.f) == 0.f);
}

TEST(ground_prints, water_stands_in_deep_prints_of_soaked_ground)
{
    using namespace xray::render::prints;
    CHECK(water_share(0.f, 1.f) == 0.f);
    CHECK(water_share(1.f, 0.f) == 0.f);
    CHECK_NEAR(water_share(1.f, 1.f), 1.f, 1e-6f);
    CHECK(water_level(1.f) < water_level(0.2f));
    const Print earth = step_in(Softnesses{}, "earth");
    CHECK(earth.depth(1.f, 1.f) > water_level(1.f) + 0.012f);
}

TEST(ground_prints, a_tile_is_worked_on_when_its_time_has_come)
{
    using namespace xray::render::prints;
    const auto everywhere = [](u32) { return true; };
    const auto nowhere = [](u32) { return false; };
    Land land;
    xr_vector<Land::Due> dues;
    land.press(home, 0.04f);
    CHECK(land.size() == 1 && land.holds(home));
    land.advance(1.f, 1.f);
    land.step(everywhere, 32, dues);
    CHECK(dues.empty());
    // Dry ground hardly brings the time nearer.
    land.advance(60.f, flow(0.f, 1.f));
    land.step(everywhere, 32, dues);
    CHECK(dues.empty());
    land.advance(1.f, 1.f);
    land.step(nowhere, 32, dues);
    CHECK(dues.empty());
    land.advance(0.4f, 1.f);
    land.step(everywhere, 32, dues);
    CHECK(dues.size() == 1 && !dues[0].gone);
    CHECK_NEAR(dues[0].seconds, 3.f, 0.01f);
    // Once is enough.
    dues.clear();
    land.step(everywhere, 32, dues);
    CHECK(dues.empty());
}

TEST(ground_prints, a_far_tile_waits_and_is_made_up_for)
{
    using namespace xray::render::prints;
    const auto nowhere = [](u32) { return false; };
    Land land;
    xr_vector<Land::Due> dues;
    Land::Due due{};
    land.press(home, 0.04f);
    CHECK(!land.settle(home, due));
    CHECK(!land.settle(home + 1, due));
    land.advance(k_half_life, 1.f);
    land.step(nowhere, 32, dues);
    CHECK(dues.empty());
    CHECK(land.settle(home, due));
    CHECK_NEAR(due.seconds, k_half_life, 0.01f);
    CHECK(!land.settle(home, due));
    // Two centimetres are left: after four more halves it is still told apart, after five it is gone.
    land.advance(4.f * k_half_life, 1.f);
    land.step(nowhere, 32, dues);
    CHECK(dues.empty() && !land.empty());
    land.advance(k_half_life, 1.f);
    land.step(nowhere, 32, dues);
    CHECK(dues.size() == 1 && dues[0].gone && dues[0].tile == home);
    CHECK(land.empty());
}

TEST(ground_prints, a_new_print_keeps_a_tile)
{
    using namespace xray::render::prints;
    const auto everywhere = [](u32) { return true; };
    Land land;
    xr_vector<Land::Due> dues;
    land.press(home, 0.04f);
    land.advance(8.f * k_half_life, 1.f);
    // Pressed again before it was found gone: the new print starts from now.
    land.press(home, 0.03f);
    land.step(everywhere, 32, dues);
    CHECK(dues.empty() && land.holds(home));

    for (u32 i = 0; i < 100; ++i)
        land.press(home + i, 0.04f);
    land.advance(k_step, 1.f);
    land.step(everywhere, 32, dues);
    CHECK(dues.size() == 32);
    dues.clear();
    for (u32 frame = 0; frame < 4; ++frame)
    {
        xr_vector<Land::Due> some;
        land.step(everywhere, 32, some);
        dues.insert(dues.end(), some.begin(), some.end());
    }
    CHECK(dues.size() == 68, "%u", u32(dues.size()));

    land.keep([](u32 which) { return which == home; });
    CHECK(land.size() == 1);
    land.clear();
    CHECK(land.empty());
}

TEST(ground_prints, both_languages_agree)
{
    using namespace xray::render::prints;
    const std::string common = shader_text("da_prints_common.h");
    CHECK_NEAR(number_of(common, "DA_PR_CAP"), k_cap, 1e-6f);
    CHECK_NEAR(number_of(common, "DA_PR_SLOPE"), k_slope_cap, 1e-6f);
    const std::string stamp = shader_text("da_prints_stamp.cs");
    CHECK_NEAR(number_of(stamp, "FORM_BOOT"), float(Form::Boot), 1e-6f);
    CHECK_NEAR(number_of(stamp, "FORM_BOWL"), float(Form::Bowl), 1e-6f);
    // The snow's passes clear and scroll these maps too: one word for ground that nothing pressed.
    CHECK(shader_text("da_snow_common.h").find("#define DA_SN_UNTOUCHED 0xFFFFFFFFu") != std::string::npos);
    CHECK(common.find("#define DA_PR_UNTOUCHED\t0xFFFFFFFFu") != std::string::npos);
    const std::string frame = shader_text("shared/frame_constants.h");
    for (const pcstr name : {"float4 da_prints_xf;", "float4 da_prints_look;"})
        CHECK(frame.find(name) != std::string::npos, "%s", name);
    // One water in a print for all that draw a puddle.
    for (const pcstr name : {"da_puddle_refl.ps", "rain_patch_normal.ps", "da_prints.h"})
        CHECK(shader_text(name).find("da_print_water(") != std::string::npos, "%s", name);
    for (const pcstr name : {"da_puddle_refl.s", "da_puddle_refl_req.s"})
        CHECK(shader_text(name).find("$user$da_prints") != std::string::npos, "%s", name);
}

TEST(ground_prints, the_passes_compile)
{
    for (const std::string name : {"da_prints_stamp.cs", "da_prints_ooze.cs", "da_prints_pool.cs", "da_prints_composite.cs"})
    {
        const std::string source = shader_text(name);
        gvk::shader::CompileRequest request;
        request.source = source.data();
        request.size = source.size();
        request.name = name.c_str();
        request.entry = "main";
        request.target = "cs_6_6";
        request.include = [](void*, const char* const included, std::string& text) {
            text = shader_text(included);
            return !text.empty();
        };
        gvk::shader::CompileResult result;
        CHECK(gvk::shader::Compile(request, result), "%s: %s", name.c_str(), result.messages.c_str());
    }
}
