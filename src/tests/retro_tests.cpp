// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What returns the light of a lamp to the one who bears it (RetroLight.h, RetroConfig.h): the lobe, what is left out
// without a look at the pixels, the disc of an eye, and the config, the game's own among them.
#include "xrCore/xrCore.h"
#include "xrCore/xr_ini.h"
#include "Layers/Vulkan/Render/RetroConfig.h"

#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

using namespace xray::render;

namespace
{
std::string packaged(const std::string& name)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

retro::Config config_of(std::string text)
{
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader, "");
    return retro::Config(ini);
}

Fvector direction(tests::Random& random)
{
    for (;;)
    {
        Fvector out{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)};
        const float length = out.magnitude();
        if (length > .1f && length < 1.f)
            return out.mul(1.f / length);
    }
}

// A direction within the angle, radians, of another.
Fvector near_to(tests::Random& random, const Fvector& axis, float angle)
{
    Fvector side;
    side.crossproduct(axis, direction(random));
    side.normalize_safe();
    const float turn = random(0.f, angle);
    Fvector out;
    out.mul(axis, std::cos(turn));
    return out.mad(side, std::sin(turn)).normalize();
}

double shader_number(const std::string& source, const std::string& name)
{
    const size_t at = source.find("#define " + name);
    return at == std::string::npos ? -1. : std::strtod(source.c_str() + at + 8 + name.size(), nullptr);
}

constexpr float kDegree = 3.14159265f / 180.f;
} // namespace

TEST(retro, half_of_the_light_is_left_at_the_spread)
{
    for (const float spread : {.5f, 1.5f, 2.5f, 10.f})
    {
        const float width = retro::lobe_width(spread);
        CHECK_NEAR(retro::lobe(0.f, width), 1.f, 1e-5f);
        // An eye looks at the viewer: his direction is the normal.
        const Fvector normal{0.f, 0.f, 1.f}, to_lamp{std::sin(spread * kDegree), 0.f, std::cos(spread * kDegree)};
        CHECK_NEAR(retro::lobe(retro::half_angle(normal, to_lamp, normal), width), .5f, 5e-3f);
        CHECK(retro::lobe(retro::kLobeEdge * width * 1.0001f, width) <= 1e-5f);
        CHECK(retro::lobe(retro::kLobeEdge * width * .9f, width) > 0.f);
    }
}

TEST(retro, a_tilted_sheet_returns_the_light_to_the_lamp)
{
    // The lamp and the viewer in one place: whole, whichever way the sheet looks.
    tests::Random random;
    const float width = retro::lobe_width(1.5f);
    for (u32 i = 0; i < 500; ++i)
    {
        const Fvector normal = direction(random), to_both = near_to(random, normal, 80.f * kDegree);
        CHECK_NEAR(retro::lobe(retro::half_angle(normal, to_both, to_both), width), 1.f, 1e-3f);
    }
}

TEST(retro, nothing_returns_past_the_reach)
{
    tests::Random random;
    for (const float spread : {1.5f, 2.5f})
    {
        const float width = retro::lobe_width(spread), reach = retro::lobe_reach(width);
        CHECK(reach > spread * kDegree && reach < 1.f);
        for (u32 i = 0; i < 4000; ++i)
        {
            const Fvector normal = direction(random);
            const Fvector to_lamp = near_to(random, normal, 85.f * kDegree), to_viewer = near_to(random, normal, 85.f * kDegree);
            if (std::acos(std::clamp(to_lamp.dotproduct(to_viewer), -1.f, 1.f)) > reach + 1e-3f)
                CHECK(retro::lobe(retro::half_angle(normal, to_lamp, to_viewer), width) == 0.f);
        }
    }
}

TEST(retro, no_sheet_that_returns_light_is_left_out)
{
    tests::Random random;
    const float width = retro::lobe_width(2.5f), reach = retro::lobe_reach(width);
    u32 lit = 0, left_out = 0;
    for (u32 i = 0; i < 20000; ++i)
    {
        const Fvector viewer{};
        Fvector centre;
        centre.mul(direction(random), random(1.f, 60.f));
        const float radius = random(.05f, 3.f);

        retro::Lamp lamp{};
        lamp.place.mul(direction(random), random(0.f, 8.f));
        lamp.inv_reach2 = 1.f / _sqr(random(5.f, 80.f));
        lamp.cos_half = i % 3 ? std::cos(random(5.f, 60.f) * kDegree) : -2.f;
        Fvector to_centre;
        to_centre.sub(centre, lamp.place).normalize();
        lamp.dir = near_to(random, to_centre, 70.f * kDegree);

        const bool taken = retro::may_return(centre, radius, viewer, lamp, reach);
        left_out += !taken;
        for (u32 k = 0; k < 8; ++k)
        {
            Fvector point;
            point.mad(centre, direction(random), radius * random(0.f, .999f));
            Fvector to_lamp, to_viewer;
            to_lamp.sub(lamp.place, point);
            to_viewer.sub(viewer, point);
            const float d = to_lamp.magnitude();
            if (d * d * lamp.inv_reach2 >= 1.f || d < .01f || to_viewer.magnitude() < .01f)
                continue;
            to_lamp.mul(1.f / d);
            to_viewer.normalize();
            if (-to_lamp.dotproduct(lamp.dir) < lamp.cos_half)
                continue;
            // The normal that returns the most: half way between the two.
            Fvector normal;
            normal.add(to_lamp, to_viewer);
            if (normal.magnitude() < .1f)
                continue;
            normal.normalize();
            if (retro::lobe(retro::half_angle(normal, to_lamp, to_viewer), width) <= 0.f)
                continue;
            ++lit;
            CHECK(taken);
        }
    }
    CHECK(lit > 1000);
    CHECK(left_out > 1000);
}

TEST(retro, an_eye_takes_the_lamps_that_reach_it)
{
    const Fvector eye{0.f, 0.f, 10.f}, to_viewer{0.f, 0.f, -1.f};
    const float width = retro::lobe_width(2.5f);
    retro::Lamp lamp{{0.f, 0.f, 0.f}, 1.f / _sqr(20.f), {0.f, 0.f, 1.f}, std::cos(30.f * kDegree), 0};
    CHECK_NEAR(retro::returned(eye, to_viewer, lamp, width), 1.f, 1e-4f);
    lamp.dir.set(0.f, 0.f, -1.f); // turned away
    CHECK(retro::returned(eye, to_viewer, lamp, width) == 0.f);
    lamp.cos_half = -2.f; // it shines every way
    CHECK(retro::returned(eye, to_viewer, lamp, width) > .99f);
    lamp.inv_reach2 = 1.f / _sqr(9.f); // too weak
    CHECK(retro::returned(eye, to_viewer, lamp, width) == 0.f);
    lamp.inv_reach2 = 1.f / _sqr(20.f);
    lamp.place.set(8.f, 0.f, 0.f); // far aside
    CHECK(retro::returned(eye, to_viewer, lamp, width) == 0.f);
}

TEST(retro, a_small_eye_keeps_its_light)
{
    for (const float facing : {1.f, .8f, .5f})
    {
        for (const float pixel : {.0001f, .004f, .008f, .02f, .5f})
        {
            const float radius = .008f;
            const retro::Footprint disc = retro::footprint(radius, facing, pixel);
            CHECK(disc.narrow >= pixel && disc.wide >= disc.narrow);
            // The light over the disc's area with its soft edge, against that of the eye.
            const float edge = pixel / disc.narrow;
            const float area = disc.wide * disc.narrow * (1.f + edge * edge / 12.f);
            CHECK_NEAR(disc.share * area / (radius * radius * facing), 1.f, 1e-4f);
        }
    }
    CHECK_NEAR(retro::footprint(.008f, 1.f, 1e-6f).share, 1.f, 1e-4f);
}

TEST(retro, an_eye_shows_from_the_front)
{
    CHECK(retro::opened(1.f) == 1.f);
    CHECK(retro::opened(std::cos(39.f * kDegree)) == 1.f);
    CHECK(retro::opened(std::cos(66.f * kDegree)) == 0.f);
    CHECK(retro::opened(-1.f) == 0.f);
    float before = 1.f;
    for (float angle = 0.f; angle < 90.f; angle += 1.f)
    {
        const float now = retro::opened(std::cos(angle * kDegree));
        CHECK(now <= before);
        before = now;
    }
}

TEST(retro, the_disc_stands_before_the_eye_on_its_ray)
{
    tests::Random random;
    const float pixel = .0007f;
    for (u32 i = 0; i < 500; ++i)
    {
        const Fvector viewer{random(-50.f, 50.f), random(-5.f, 5.f), random(-50.f, 50.f)};
        const Fvector to_eye = direction(random);
        const float away = random(.5f, 70.f);
        retro::Eye eye{};
        eye.place.mad(viewer, to_eye, away);
        Fvector back;
        back.mul(to_eye, -1.f);
        eye.axis = near_to(random, back, 60.f * kDegree);
        eye.light.set(1.f, 2.f, 3.f);
        eye.radius = .008f;
        eye.width = .001f;
        retro::EyeRecord disc;
        CHECK(retro::make_disc(eye, viewer, pixel, disc));

        Fvector to_disc{disc.place.x, disc.place.y, disc.place.z};
        to_disc.sub(viewer);
        const float nearer = to_disc.magnitude();
        CHECK(nearer < away && nearer >= away * .49f);
        CHECK_NEAR(to_disc.dotproduct(to_eye) / nearer, 1.f, 1e-4f);
        // Its size on the screen is what it would be at the eye, two pixels across at the least.
        const Fvector wide{disc.wide.x, disc.wide.y, disc.wide.z}, narrow{disc.narrow.x, disc.narrow.y, disc.narrow.z};
        const float screen_wide = wide.magnitude() / nearer, screen_narrow = narrow.magnitude() / nearer;
        CHECK_NEAR(screen_wide * away, std::max(eye.radius, pixel * away), 1e-4f * away);
        CHECK(screen_narrow <= screen_wide * 1.001f && screen_narrow >= pixel * .99f);
        CHECK_NEAR(disc.wide.w, screen_narrow / pixel, .02f * disc.wide.w);
        CHECK_NEAR(wide.dotproduct(narrow), 0.f, 1e-6f);
        CHECK(disc.place.w == eye.width && disc.light.y == disc.light.x * 2.f);
        CHECK(disc.lamps[0] == 0);
    }

    // From behind the head and from within the eye there is none.
    retro::EyeRecord none;
    const retro::Eye eye{{0.f, 0.f, 5.f}, {0.f, 0.f, 1.f}, {1.f, 1.f, 1.f}, .01f, .001f, 0};
    CHECK(!retro::make_disc(eye, {0.f, 0.f, 0.f}, pixel, none));
    CHECK(!retro::make_disc(eye, eye.place, pixel, none));
}

TEST(retro, lamps_are_packed_as_the_shader_reads_them)
{
    CHECK(retro::pack_lamp(0, 1.f) == (1u | 255u << 16));
    CHECK(retro::pack_lamp(255, .5f) == (256u | 128u << 16));
    CHECK((retro::pack_lamp(7, 2.f) >> 16) == 255u);

    const std::string source = packaged("shaders/r3/da_retro.h");
    CHECK(!source.empty());
    CHECK(shader_number(source, "DA_RETRO_EDGE") == retro::kLobeEdge);
    CHECK(shader_number(source, "DA_RETRO_EYE_STRIDE") == sizeof(retro::EyeRecord));
    CHECK(shader_number(source, "DA_RETRO_LAMPS") == retro::kLamps);
    CHECK(shader_number(source, "DA_RETRO_PARTS") == retro::kParts);
}

TEST(retro, the_mask_with_the_most_letters_holds)
{
    const retro::Config config = config_of("[eyes_of_models]\r\n"
                                           "monsters\\dog\\* = eyes\r\n"
                                           "monsters\\dog\\*_big = eyes, 1.5\r\n"
                                           "monsters\\dog\\*_dead = none\r\n"
                                           "monsters/cat/cat = other\r\n"
                                           "monsters\\boar = absent\r\n"
                                           "[eyes]\r\neye_a = Head, 1, 2, 3, 0, 0, 2\r\neye_b = bone_b\r\nradius = 0.01\r\n"
                                           "color = 1, 0.5, 0\r\nstrength = 10\r\n"
                                           "[other]\r\neye_a = head\r\n"
                                           "[sheets_of_textures]\r\nprop\\sign? = signs\r\nprop\\sign2 = none\r\n"
                                           "[signs]\r\npart_1 = 0, 0, 0.5, 1\r\n");
    float scale = 0.f;
    const retro::Config::Eyes* const eyes = config.eyes_of("Monsters/dog\\dog_red", scale);
    CHECK(eyes);
    if (!eyes)
        return;
    CHECK(scale == 1.f);
    CHECK(config.eyes_of("monsters\\dog\\dog_red_big", scale) == eyes);
    CHECK(scale == 1.5f);
    CHECK(!config.eyes_of("monsters\\dog\\dog_red_dead", scale));
    CHECK(!config.eyes_of("monsters\\boar", scale));
    CHECK(!config.eyes_of("monsters\\dogs", scale));
    CHECK(!config.eyes_of("", scale));
    CHECK(config.eyes_of("monsters\\cat\\cat", scale) && config.eyes_of("monsters\\cat\\cat", scale) != eyes);

    CHECK(eyes->places.size() == 2);
    if (eyes->places.size() == 2)
    {
        const retro::Config::EyePlace &placed = eyes->places[0], &at_bone = eyes->places[1];
        CHECK(placed.bone == "head" && placed.placed && placed.place.y == 2.f && placed.axis.z == 1.f);
        CHECK(at_bone.bone == "bone_b" && !at_bone.placed && at_bone.axis.z == 1.f);
    }
    CHECK_NEAR(eyes->light.x, 10.f, 1e-5f);
    CHECK_NEAR(eyes->light.y, 5.f, 1e-5f);
    CHECK_NEAR(eyes->radius, .01f, 1e-6f);

    const u32 sheet = config.sheet_of("prop\\sign1");
    CHECK(sheet && sheet == config.sheet_of("PROP\\sign3"));
    CHECK(!config.sheet_of("prop\\sign2") && !config.sheet_of("prop\\sign") && !config.sheet_of("$null"));
    if (sheet)
    {
        CHECK(config.sheet(sheet).part_count == 1);
        CHECK_NEAR(config.sheet(sheet).reach, retro::lobe_reach(config.sheet(sheet).width), 1e-6f);
    }
}

TEST(retro, bad_lines_are_left_out)
{
    std::string text = "[eyes_of_models]\r\na = eyes, -2\r\n"
                       "[eyes]\r\neye_1 = bone, 1, 2\r\neye_2 = bone, 1, 2, x\r\neye_3 = bone, 0, 0, 0, 0, 0, 0\r\n"
                       "eye_4 = bone, 0, 0, 0\r\ncolor = 1, 2\r\nstrength = 1\r\n"
                       "[sheets_of_textures]\r\nb = signs\r\n"
                       "[signs]\r\npart_no = 0, 0, 1\r\npart_flat = 0.5, 0, 0.5, 1\r\n";
    for (u32 i = 0; i < 10; ++i)
        text += "part_" + std::to_string(i) + " = 0, 0, 1, 1\r\n";
    const retro::Config config = config_of(std::move(text));
    float scale = 0.f;
    const retro::Config::Eyes* const eyes = config.eyes_of("a", scale);
    CHECK(eyes && eyes->places.size() == 1 && scale == 1.f);
    CHECK(eyes && eyes->light.x == 1.f && eyes->light.z == 1.f);
    const u32 sheet = config.sheet_of("b");
    CHECK(sheet && config.sheet(sheet).part_count == retro::kParts);

    const retro::Config empty = config_of("");
    CHECK(!empty.eyes_of("a", scale) && !empty.sheet_of("a"));
}

TEST(retro, the_game_knows_its_animals_and_signs)
{
    std::string text = packaged("configs/dead_air_x64_retroreflection.ltx");
    CHECK(!text.empty());
    const retro::Config config = config_of(std::move(text));
    const struct
    {
        pcstr model;
        float scale; // 0: it has no eyes that shine
    } models[]{
        {"monsters\\dog\\dog_red", 1.f}, {"monsters\\dog\\dog_red_big", 1.05f}, {"monsters\\dog\\dog_red_small", .85f},
        {"monsters\\dog\\dog_red_dead", 0.f}, {"monsters\\dog\\dog", 0.f}, {"monsters\\dog\\dog_brown_big", 0.f},
        {"monsters\\pseudodog\\pseudodog_grey_small", .75f}, {"monsters\\pseudodog\\pseudodog_big_dead", 0.f},
        {"monsters\\up_monsters\\pseudodog_noah", 1.f}, {"monsters\\cat\\ca1", 1.f}, {"monsters\\cat\\cat_strong4", 1.1f},
        {"monsters\\cat\\cat_weak", .75f}, {"monsters\\chimera\\chimera3_big", 1.22f}, {"monsters\\chimera\\chimera_small", .75f},
        {"monsters\\chimera\\chimera4_big_dead", 0.f}, {"monsters\\mutant_boar\\mutant_boar_strong", 1.f},
        {"monsters\\mutant_boar\\mutant_boar2_small", .85f}, {"monsters\\mutant_boar\\mutant_boar2_dead", 0.f},
        {"monsters\\flesh\\flesh_strong", 1.f}, {"monsters\\flesh\\flesh2_big", 1.2f}, {"monsters\\flesh\\flesh_marsh", 0.f},
        {"monsters\\flesh\\flesh2_small_dead", 0.f}, {"monsters\\tushkano\\tushkano4", 1.f},
        {"monsters\\tushkano\\tushkano_big", 1.15f}, {"monsters\\tushkano\\tushkano_big3", 1.15f},
        {"monsters\\tushkano\\tushkano_small2", .8f}, {"monsters\\tushkano\\tushkano_big_dead", 0.f},
        {"monsters\\tushkano\\tushkano_small4_dead", 0.f}, {"monsters\\rat\\rat_3", 1.f}, {"monsters\\rat\\rat_weak1", 1.f},
        {"monsters\\rat\\rat_strong1", 1.333f}, {"monsters\\krovosos\\krovosos", 0.f}, {"actors\\stalker_hero\\stalker_hero_1", 0.f},
    };
    for (const auto& known : models)
    {
        float scale = 0.f;
        const retro::Config::Eyes* const eyes = config.eyes_of(known.model, scale);
        CHECK(bool(eyes) == (known.scale > 0.f), "%s", known.model);
        if (!eyes)
            continue;
        CHECK_NEAR(scale, known.scale, 1e-4f, "%s", known.model);
        CHECK(eyes->places.size() == 2, "%s", known.model);
        CHECK(eyes->radius >= .003f && eyes->radius <= .02f && eyes->light.x > 1.f, "%s", known.model);
        for (const retro::Config::EyePlace& eye : eyes->places)
            CHECK(eye.placed && eye.place.magnitude() < 2.f && eye.place.y > .1f, "%s", known.model);
    }

    for (const pcstr texture : {"prop\\prop_signs", "prop\\prop_signs_04", "prop\\prop_signs_05", "sign\\sign_stop",
             "sign\\sign_stop1", "sign\\sign_stop1_rotten", "sign\\sign_height2", "sign\\sign_znaki"})
    {
        const u32 sheet = config.sheet_of(texture);
        CHECK(sheet, "%s", texture);
        if (!sheet)
            continue;
        const retro::Config::Sheet& look = config.sheet(sheet);
        CHECK(look.light.x > 1.f && look.reach > 0.f, "%s", texture);
        for (u32 i = 0; i < look.part_count; ++i)
            CHECK(look.parts[i].x >= 0.f && look.parts[i].z <= 1.f && look.parts[i].w <= 1.f, "%s", texture);
    }
    CHECK(config.sheet(config.sheet_of("prop\\prop_signs")).part_count == 7);
    CHECK(!config.sheet_of("sign\\sign_radiation") && !config.sheet_of("prop\\prop_signs_rear"));
}
