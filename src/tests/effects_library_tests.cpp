// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The standard library: every module of it stands wherever it may and plays, on the processor and as a program for the
// video card, and those with an answer that is known give it.
#include "effects_stage.h"
#include "xrEngine/env/Wind.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

using namespace tests::of_effects;

namespace
{
// They ask what only the processor can answer.
constexpr std::string_view of_the_world[]{"follow_way", "begin_on_lane", "follow_lane", "visit_place", "avoid_bodies", "stand_on_ground", "stay_on_ground"};

// What an input without a default is given.
std::string given_for(const Input& input)
{
    return input.name == "model" ? "\"square\"" : input.type == "vec3" ? "(0.5, 1, 0.25)" : input.type == "vec4" || input.type == "color" ? "(0.5, 1, 0.25, 1)" : input.type == "quat" ? "(0, 0, 0, 1)" :
        input.type == "vec2" ? "(0.5, 1)" : input.type == "bool" ? "true" : input.type == "text" ? "\"seat\"" : "0.75";
}

std::string call_of(const Module& module, const std::string& more)
{
    std::string text = module.name + "(";
    for (const Input& input : module.inputs)
        if (!input.value && input.type != "symbol")
            text += std::format("{}{} = {}", text.back() == '(' ? "" : ", ", input.name, given_for(input));
    if (!more.empty())
        text += (text.back() == '(' ? "" : ", ") + more;
    return text + ")";
}

// What stands before a module so that it finds what it speaks of.
std::string before(const std::string_view module, const std::string_view stage)
{
    if (stage == "particle.spawn")
        return module == "velocity_outwards" ? "place_in_ball()" : module.starts_with("beam") || module == "taper" ? "beam_points()" : "";
    if (module == "hold_to_body")
        return "particle.pick = 0.5";
    if (module == "roll")
        return "collide()";
    if (module == "beam_crooked")
        return "beam(to = (0, 0, 5))";
    return "";
}

struct Shot
{
    std::vector<Record> records;
    bool ok = false;
};

Shot play(const std::string& text, const float seconds, const float dt = 1.f / 60.f)
{
    Shot played;
    std::vector<Problem> problems;
    const auto effect = compiled(text, problems);
    tell(problems);
    if (!effect)
    {
        printf("    %s\n", text.c_str());
        return played;
    }
    EmptyWorld world;
    Player player([](std::string_view) { return nullptr; }, &world);
    player.play(effect, {.place = {.position = {0, 2, 0}}, .seed = 5});
    for (float at = 0; at + dt * 0.5f < seconds; at += dt)
        player.tick({.dt = dt, .wind = {1, 0, 0}, .open_wind = {1, 0, 0}});
    Show show;
    show.make(player, {});
    const auto records = show.records(Shown::Sprites);
    for (const Drawn& drawn : show.drawn(Shown::Sprites))
        played.records.insert(played.records.end(), records.begin() + drawn.first, records.begin() + drawn.first + drawn.count);
    played.ok = true;
    return played;
}

std::string emitter_of(const std::string_view settings, const std::string_view emitter, const std::string_view spawn, const std::string_view update, const std::string_view rest = "")
{
    return std::format("effect tested {{ emitter e {{ {} most = 500 emitter.update {{ {} }} particle.spawn {{ {} }} particle.update {{ {} }} {} sprites {{ sort = none }} }} }}",
        settings, emitter, spawn, update, rest);
}
} // namespace

TEST(effects_library, every_module_plays)
{
    std::vector<Problem> problems;
    const auto standard = shelf().standard(problems);
    tell(problems);
    u32 count = 0;
    std::set<std::string> names;
    for (const auto& file : standard->files())
        for (const Module& module : file->modules)
        {
            CHECK(names.insert(module.name).second, "'%s' is there twice", module.name.c_str());
            if (module.name.starts_with("show_") || module.name.starts_with("classic_"))
                continue;
            CHECK(!module.stages.empty(), "'%s' does not say where it stands", module.name.c_str());
            // Each of its symbols takes every turn.
            std::vector<std::string> ways{""};
            for (const Input& input : module.inputs)
                for (size_t i = 1; i < input.symbols.size(); ++i)
                    ways.push_back(std::format("{} = {}", input.name, input.symbols[i]));
            for (const std::string& stage : module.stages)
                for (const std::string& way : ways)
                    for (const std::string_view target : {"processor", "card"})
                        for (const std::string_view space : {"world", "local"})
                        {
                            const bool on_card = target == "card";
                            const std::string its = before(module.name, stage) + " " + call_of(module, way);
                            const std::string birth = "particle.lifetime = 5 particle.velocity = (1, 0.5, 0) " + before(module.name, "particle.spawn") + " ";
                            const std::string text = emitter_of(std::format("target = \"{}\" space = \"{}\"", target, space),
                                stage == "emitter.update" ? "spawn_rate(per_second = 60) " + its : "spawn_rate(per_second = 60)",
                                stage == "particle.spawn" ? birth + its : birth, stage == "particle.update" ? its : "",
                                stage == "stage" ? "stage near (pairs = 1) { " + its + " }" : "");
                            if (on_card)
                            {
                                std::vector<Problem> wrong;
                                const auto effect = compiled(text, wrong);
                                if (std::ranges::find(of_the_world, module.name) != std::end(of_the_world))
                                {
                                    CHECK(!effect && !wrong.empty() && wrong[0].text.contains("the video card does not know"), "'%s'", module.name.c_str());
                                    continue;
                                }
                                tell(wrong);
                                CHECK(effect && effect->emitters[0].card, "'%s' is not for the video card", module.name.c_str());
                                continue;
                            }
                            const Shot played = play(text, 0.5f);
                            CHECK(played.ok, "%s in %s", module.name.c_str(), stage.c_str());
                            for (const Record& record : played.records)
                                for (const u32 i : {0, 1, 2})
                                    if (!std::isfinite(cell(record, i)))
                                    {
                                        CHECK(false, "'%s' in %s leads nowhere", its.c_str(), stage.c_str());
                                        break;
                                    }
                            ++count;
                        }
        }
    printf("    %zu modules, %u ways to use them\n", names.size(), count);
}

// An effect that ticks seldom goes the same way: weight, wind and drag are solved without an error.
TEST(effects_library, a_step_of_any_length_goes_the_same_way)
{
    for (const std::string_view update : {"gravity()", "gravity() drag(amount = 0.7)", "wind(share = 3) gravity() drag(amount = 0.2)"})
    {
        const std::string text = emitter_of("interpolate = false", "spawn(count = emitter.age <= engine.dt * 1.5 ? int(1) : int(0))",
            "particle.lifetime = 9 particle.velocity = (1, 5, 0)", update);
        const Shot often = play(text, 2.f + 1 / 120.f, 1 / 120.f), seldom = play(text, 2.f + 1 / 16.f, 1 / 16.f);
        CHECK(often.records.size() == 1 && seldom.records.size() == 1);
        if (often.records.size() == 1 && seldom.records.size() == 1)
            for (const u32 axis : {0, 1})
                CHECK_NEAR(cell(often.records[0], axis), cell(seldom.records[0], axis), 0.02);
    }
}

TEST(effects_library, things_fall_and_lie)
{
    // Dropped from two metres onto a floor at 0, each ends on it and stays there.
    const Shot fallen = play(emitter_of("", "spawn_burst(count = 50)", "particle.lifetime = 60 particle.velocity = random_direction() * 3",
        "gravity() collide(bounce = 0.4, friction = 0.5, radius = 0.05)"), 12.f);
    CHECK(fallen.records.size() == 50, "%zu are left", fallen.records.size());
    for (const Record& record : fallen.records)
        CHECK(cell(record, 1) > 0.02f && cell(record, 1) < 0.08f, "one is at %g", cell(record, 1));

    // On a rod of a metre nobody leaves its length.
    const Shot swinging = play(emitter_of("", "spawn_burst(count = 20)", "particle.lifetime = 60 particle.position += random_direction()",
        "gravity() keep_distance(length = 1)"), 3.f);
    CHECK(swinging.records.size() == 20);
    for (const Record& record : swinging.records)
        CHECK_NEAR(std::hypot(cell(record, 0), cell(record, 1) - 2, cell(record, 2)), 1, 1e-3);
}

TEST(effects_library, shapes_hold_their_measures)
{
    const auto check = [](const std::string_view place, const auto& holds) {
        const Shot played = play(emitter_of("ages = false motion = none", "spawn_burst(count = 400)", place, ""), 0.1f);
        CHECK(played.records.size() == 400);
        u32 outside = 0;
        Fvector middle{};
        for (const Record& record : played.records)
        {
            const Fvector at{cell(record, 0), cell(record, 1) - 2, cell(record, 2)};
            outside += !holds(at);
            middle.mad(at, 1 / 400.f);
        }
        CHECK(!outside, "%u of '%s' are out of place", outside, std::string(place).c_str());
        return middle;
    };
    const auto flat = [](const Fvector& a) { return std::hypot(a.x, a.z); };
    const Fvector ball = check("place_in_ball(radius = 2, hollow = 0.5)", [](const Fvector& a) { return a.magnitude() > 0.999f && a.magnitude() < 2.001f; });
    CHECK(ball.magnitude() < 0.3f, "the ball leans by %g", ball.magnitude());
    const Fvector even = check("place_in_ball(radius = 1, hollow = 1, spread = even)", [](const Fvector& a) { return std::abs(a.magnitude() - 1) < 1e-3f; });
    CHECK(even.magnitude() < 0.01f, "the even ball leans by %g", even.magnitude());
    check("place_in_ball(radius = 1, hollow = 1, angle = 90)", [](const Fvector& a) { return a.y > 0.7f; });
    check("place_in_box(size = (1, 2, 4), on = surface)", [](const Fvector& a) {
        const float x = std::abs(a.x) * 2, y = std::abs(a.y), z = std::abs(a.z) * 0.5f;
        return std::abs(std::max({x, y, z}) - 1) < 1e-3f;
    });
    check("place_in_cylinder(radius = 1, height = 3, hollow = 1)", [&](const Fvector& a) { return std::abs(flat(a) - 1) < 1e-3f && std::abs(a.y) <= 1.5f; });
    check("place_in_cone(length = 2, angle = 90)", [&](const Fvector& a) { return a.y >= 0 && a.y <= 2 && flat(a) <= a.y + 1e-3f; });
    check("place_in_torus(radius = 3, thickness = 0.5, hollow = 1)", [&](const Fvector& a) { return std::abs(std::hypot(flat(a) - 3, a.y) - 0.5f) < 1e-3f; });
    check("place_on_grid(cells = (10, 4, 10), spacing = (1, 1, 1))", [](const Fvector& a) { return std::abs(a.x * 2 - std::round(a.x * 2)) < 1e-3f && std::abs(a.y) < 1.51f; });
}

TEST(effects_library, functions_know_their_answers)
{
    // Each is written as a truth: how far it is off goes into the place.
    constexpr std::string_view zero[]{
        "length(hsv_to_rgb(rgb_to_hsv((0.2, 0.7, 0.4))) - (0.2, 0.7, 0.4))",
        "length(bezier((0, 0, 0), (1, 0, 0), (2, 0, 0), (3, 0, 0), 0.4) - (1.2, 0, 0))",
        "triangle_wave(0.25) - 1", "triangle_wave(0.75) + 1", "triangle_wave(0)", "ease_in_out(0.5) - 0.5", "there_and_back(1) - 1", "there_and_back(2)",
        "length(slerp((0, 0, 0, 1), turn_about((0, 1, 0), 1), 0.5) - turn_about((0, 1, 0), 0.5))",
        "length(rotate(turn_between((1, 0, 0), (0, 0, 1)), (1, 0, 0)) - (0, 0, 1))",
        "length(rotate(turn_to((1, 2, 3)), (0, 0, 1)) - normalize((1, 2, 3)))",
        "length(closest_on_line((1, 1, 0), (0, 0, 0), (5, 0, 0)) - (1, 0, 0))",
        "snap(0.37, 0.25) - 0.25", "luminance((1, 1, 1)) - 1", "length(rotate2((1, 0), 1.5707963) - (0, 1))", "smooth_min(1, 5, 0.5) - 1",
        "rain_at((4, 2, 0)) - 0.5", "rain_at((-4, 2, 0))"};
    for (const std::string_view what : zero)
    {
        const Shot played = play(emitter_of("ages = false motion = none", "spawn_burst(count = 1)", std::format("particle.position = ({}, 0, 0)", what), ""), 0.1f);
        CHECK(played.records.size() == 1);
        if (played.records.size() == 1)
            CHECK(std::abs(cell(played.records[0], 0)) < 2e-3f, "'%s' is off by %g", std::string(what).c_str(), cell(played.records[0], 0));
    }
}

// The gusts as the video card works them out are those of the weather's own field.
TEST(effects_library, gusts_are_the_weathers)
{
    env::WindFrame air = env::StillAir();
    air.dir = 0.8f;
    air.norm = 0.6f;
    air.field_ofs = {123.4f, -45.6f};
    std::vector<Problem> problems;
    const auto effect = compiled(emitter_of("ages = false motion = none", "spawn_burst(count = 1)",
        "particle.position = wind_at_on_card(engine.position)", ""), problems);
    tell(problems);
    if (!effect)
        return;
    for (u32 i = 0; i < 200; ++i)
    {
        const Fvector at{float(i) * 7.3f - 500, 1.5f, float(i * i % 97) * 5.1f - 200};
        Player own([](std::string_view) { return nullptr; }, nullptr);
        own.play(effect, {.place = {.position = at}});
        for (u32 tick = 0; tick < 3; ++tick)
            own.tick({.dt = 0.02f, .open_wind = air.SteadyBreeze(1.5f), .gusts = {air.field_ofs.x, air.field_ofs.y, air.Swing()}});
        Show show;
        show.make(own, {});
        const Fvector expected = air.BreezeAt(at, 1.5f);
        CHECK(!show.records(Shown::Sprites).empty());
        for (const Record& record : show.records(Shown::Sprites))
            for (const u32 axis : {0, 1, 2})
                CHECK_NEAR(cell(record, axis), expected[axis], 0.02f + 0.01f * expected.magnitude());
    }
}
