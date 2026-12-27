// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the language of effects promises at its edges, and who answers whom while an effect plays.
#include "check.h"
#include "effects_stage.h"

#include "xrEffects/Compile/Samples.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <vector>

using namespace tests::of_effects;

namespace
{
std::string told(const std::string& text)
{
    std::vector<Problem> problems;
    (void)compiled(text, problems);
    std::string all;
    for (const Problem& problem : problems)
        all += to_text(problem) + "\n";
    return all;
}

// An emitter of one particle whose update is `body`.
std::string one(const std::string& body, const std::string& before = {})
{
    return std::string(uses) + before +
        "effect x {\nemitter e {\nemitter.update { spawn_burst(count = 1) }\nparticle.spawn { particle.lifetime = 100 particle.size = 0 }\nparticle.update {\n" +
        body + "\n}\nsprites { size = 0 }\n}\n}\n";
}

// What `body` leaves in particle.position.x.
float x_of(const std::string& body, const std::string& before = {})
{
    Stage_of stage(one(body, before));
    const Handle effect = stage.player.play("x", {});
    stage.run(0.1f);
    return stage.player.bounds_of(effect).greatest.x;
}
} // namespace

TEST(effects_language, names_end_with_their_braces)
{
    CHECK_NEAR(x_of("let sum = 0\nfor i in 0..4 { let twice = i * 2 sum += twice }\nparticle.position.x = sum"), 12, 0);
    // The name of a turn hides the one outside for that turn alone, under a condition as well.
    CHECK_NEAR(x_of("let i = 100\nlet sum = 0\nif particle.id >= 0 { for i in 0..3 { sum += float(i) } sum += i }\nparticle.position.x = sum + i"), 203, 0);
    CHECK_NEAR(x_of("let a = 1\nif particle.age >= 0 { let a = 7 a += 1 }\nparticle.position.x = a"), 1, 0);
}

TEST(effects_language, both_sides_of_a_condition_are_of_one_type)
{
    CHECK_NEAR(x_of("let a = 1\nif particle.id > 5 { a = 2 } else { a = int(3) }\nparticle.position.x = a"), 3, 0);
    CHECK_NEAR(x_of("let a = particle.id > 5 ? 2 : int(4)\nparticle.position.x = a"), 4, 0);
    CHECK(told(one("let a = (1, 2)\nif particle.id > 5 { a = (1, 2, 3) }\nparticle.position.x = a.x")).contains("a: vec2 is needed, this is vec3"));
    CHECK(told(one("let a = int(1)\nif particle.id > 5 { a = true }")).contains("int"));
}

TEST(effects_language, whole_remainders)
{
    for (const auto& [a, b] : {std::pair{7, 3}, {-7, 3}, {7, -3}, {-7, -3}, {2000000011, 7}, {-2000000011, 13}, {1999999999, 1024}, {-5, 8}})
    {
        const int rest = a % b, expected = rest && (rest < 0) != (b < 0) ? rest + b : rest;
        const std::string body = std::format("let a = int({}) * 1000 + int({}) + int(particle.id) - int(particle.id)\nparticle.position.x = float(a % int({}))", a / 1000, a % 1000, b);
        CHECK_NEAR(x_of(body), float(expected), 0, "%d %% %d", a, b);
        CHECK_NEAR(x_of(body + std::format("\nparticle.position.x = float(a % (int({}) + int(particle.id) - int(particle.id)))", b)), float(expected), 0, "%d %% a changing %d", a, b);
    }
}

TEST(effects_language, what_has_no_end_is_told)
{
    const std::string turns = "module again { code { again() } }\n", pair = "module a { code { b() } }\nmodule b { code { a() } }\n";
    CHECK(told(one("again()", turns)).contains("call one another without an end"));
    CHECK(told(one("a()", pair)).contains("call one another without an end"));
    std::string body = "let sum = 0\n";
    for (const char* const name : {"a", "b", "c", "d"})
        body += std::format("for {} in 0..64 {{ ", name);
    const std::string said = told(one(body + "sum += 1 } } } }"));
    CHECK(said.contains("a stage takes more than"), "%s", said.c_str());
    CHECK(std::ranges::count(said, '\n') == 1, "told once: %s", said.c_str());
    CHECK(told(one("for i in 0..2147483647 { }")).contains("a loop's bound"));
    CHECK(told(one("for i in 0..65 { }")).contains("a loop turns 64 times at most"));
}

TEST(effects_language, files_may_use_one_another)
{
    Stage_of stage("use \"own/a.effect\"\n" + one("particle.position.x = here()"),
        {{"own/a.effect", "use \"own/b.effect\"\nfunction here() { return there() + 1 }\nfunction one_more() { return 1 }\n"},
            {"own/b.effect", "use \"own/a.effect\"\nfunction there() { return one_more() + 3 }\n"}});
    const Handle effect = stage.player.play("x", {});
    stage.run(0.1f);
    CHECK_NEAR(stage.player.bounds_of(effect).greatest.x, 5, 0);
}

TEST(effects_language, all_may_be_killed)
{
    Stage_of stage(one("kill()"));
    const Handle effect = stage.player.play("x", {});
    stage.run(0.1f);
    CHECK(stage.player.particles_of(effect) == 0);
}

// Who tells events goes before who hears them, wherever they are written.
TEST(effects_language, an_event_is_answered_in_its_tick)
{
    const std::string told_one = "emitter first { emitter.update { life_cycle(loops = once, duration = 0.1) spawn_burst(count = 1) } "
                                 "particle.spawn { particle.lifetime = 0.05 } particle.update { event(tick, position = (1, 0, 0)) } }\n";
    const std::string hears = "emitter second { on tick of first { particle.position = event.position particle.lifetime = 10 } }\n";
    for (const bool is_behind : {true, false})
    {
        Stage_of stage(std::string(uses) + "effect x {\n" + (is_behind ? told_one + hears : hears + told_one) + "}\n");
        const Handle effect = stage.player.play("x", {});
        stage.run(1 / 60.f);
        CHECK(stage.player.particles_of(effect) == 2, "%u", stage.player.particles_of(effect));
        stage.run(0.2f);
        CHECK(stage.player.is_playing(effect));
    }
    // Two who hear one another: the last of them has died of what it tells, and is answered still.
    Stage_of ring(std::string(uses) + R"(
effect x {
    emitter ping {
        emitter.update { life_cycle(loops = once, duration = 0.1) spawn_burst(count = 1) }
        on back of pong { particle.lifetime = 10 }
        particle.spawn { particle.lifetime = 10 }
        particle.update { if particle.age > 0.005 && particle.id < 1 { event(forth) kill() } }
    }
    emitter pong {
        on forth of ping { particle.lifetime = 10 }
        particle.update { event(back) kill() }
    }
}
)");
    const Handle effect = ring.player.play("x", {});
    ring.run(0.2f);
    CHECK(ring.player.particles_of(effect) == 1, "%u", ring.player.particles_of(effect));
}

// The same name with other numbers is another channel: nobody reads what was meant for others.
TEST(effects_language, a_channel_is_its_name_and_numbers)
{
    const auto of = [](const char* const record, const char* const name, const char* const body) {
        std::vector<Problem> problems;
        const auto made = compiled(std::string(uses) + "channel noise { " + record + " }\neffect " + name + " { emitter e { " + body + " } }\n", problems);
        tell(problems);
        return made;
    };
    const auto old = of("loudness = 1", "ear", "on noise of world { particle.lifetime = 10 particle.position.x = event.loudness }");
    const auto fresh = of("position = (0, 0, 0) loudness = 1", "ear", "on noise of world { particle.lifetime = 10 particle.position = event.position }");
    CHECK(old && fresh);
    Stage_of stage("effect nothing { emitter e { } }\n");
    const Handle a = stage.player.play(old, {}), b = stage.player.play(fresh, {});
    stage.run(0.05f);
    const Layout* const record = stage.player.record_of("noise");
    CHECK(record && record->slots == 4, "scripts tell the last one");
    const float numbers[]{1, 2, 3, 4};
    CHECK(stage.player.tell("noise", numbers));
    stage.run(0.05f);
    CHECK(stage.player.particles_of(a) == 0 && stage.player.particles_of(b) == 1);
}

// What is moved from outside knows how fast it goes, whatever the frames and its own ticks are.
TEST(effects_language, a_followed_effect_knows_its_speed)
{
    for (const float frames : {24.f, 60.f, 240.f})
    {
        Stage_of stage(std::string(uses) +
            "effect x { emitter e { emitter.update { spawn_rate(per_second = 60) } particle.spawn { particle.lifetime = 0.1 particle.size = 0 particle.position = (0, engine.velocity.x, 0) } sprites { size = 0 } } }\n");
        const Handle effect = stage.player.play("x", {});
        float x = 0;
        const auto go = [&](const float seconds, const float speed) {
            for (float at = 0; at < seconds; at += 1 / frames)
            {
                x += speed / frames;
                Placement place = stage.player.place_of(effect);
                place.position = {x, 0, 0};
                stage.player.place(effect, place);
                stage.player.tick({.dt = 1 / frames});
            }
        };
        go(0.5f, 6);
        CHECK_NEAR(stage.player.bounds_of(effect).greatest.y, 6, 0.1f, "at %.0f frames", frames);
        CHECK_NEAR(stage.player.bounds_of(effect).least.y, 6, 0.1f, "at %.0f frames", frames);
        // Taken far away while it stood still.
        stage.player.pause(effect, true);
        go(0.5f, 1000);
        stage.player.pause(effect, false);
        go(0.5f, 6);
        CHECK_NEAR(stage.player.bounds_of(effect).greatest.y, 6, 0.1f, "at %.0f frames after a rest", frames);
    }
}

// An effect of one instance that begins makes room by sending the oldest away, which may be over in the same tick.
TEST(effects_language, one_leaves_and_one_comes_in_a_tick)
{
    Stage_of stage(std::string(uses) + R"(
effect flash {
    most = 2
    yields = oldest
    culled = remove
    emitter e { emitter.update { life_cycle(loops = once, duration = 0.02) spawn_burst(count = 1) } particle.spawn { particle.lifetime = 0.05 } }
}
effect chain {
    emitter e {
        emitter.update { spawn_rate(per_second = 60) }
        particle.spawn { particle.lifetime = 0.02 play("flash") }
    }
}
)");
    for (u32 i = 0; i < 40; ++i)
        stage.player.play("chain", {});
    stage.run(1.5f);
    CHECK(stage.player.count().instances <= 42, "%u", stage.player.count().instances);
    CHECK(stage.player.count().instances >= 40);
}
