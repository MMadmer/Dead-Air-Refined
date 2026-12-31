// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The system of effects: its language, its compiler, and that machine code and the interpreter give the same numbers.
#include "check.h"
#include "effects_stage.h"

#include "xrEffects/Compile/Samples.h"
#include "xrEffects/Play/Inspect.h"

#include "xrCore/xrCore.h"
#include "xrEffects/Compile/Compiler.h"
#include "xrEffects/Play/Bank.h"
#include "xrEffects/Play/Show.h"
#include "xrEffects/Program/Program.h"
#include "xrEffects/Program/Solid.h"
#include "xrEffects/Run/Runner.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <algorithm>
#include <optional>
#include <random>
#include <vector>

using namespace tests::of_effects;

namespace
{

struct Bench
{
    alignas(64) float attributes[16 * page_lanes];
    alignas(64) float instance[8 * instance_lanes];
    std::vector<float> constants;
    float tables[32];

    Bench()
    {
        std::minstd_rand random(5);
        std::uniform_real_distribution<float> some(-8.f, 8.f);
        for (float& v : attributes)
            v = some(random);
        for (float& v : instance)
            v = some(random);
        for (int i = 0; i < 32; ++i)
            tables[i] = float(i) * 0.25f;
    }

    u64 run(const Program& program, const bool native, const u32 lanes = page_lanes)
    {
        constants.clear();
        for (const u32 bits : program.constants)
            constants.push_back(std::bit_cast<float>(bits));
        const Runner runner(program, page_lanes, native);
        return runner.run({.attributes = attributes, .instance = instance, .constants = constants.data(), .tables = tables, .lanes = lanes});
    }
};

// One value written into attribute 15, run by the interpreter or as machine code.
template <typename Build>
std::vector<float> values(const bool native, Build&& build)
{
    Graph graph(Target::Processor);
    const Output output{15, build(graph)};
    const Program program = assemble(graph, {&output, 1}, no_node);
    Bench bench;
    bench.run(program, native);
    return {bench.attributes + 15 * page_lanes, bench.attributes + 16 * page_lanes};
}

bool same_bits(const float a, const float b) { return std::bit_cast<u32>(a) == std::bit_cast<u32>(b) || (std::isnan(a) && std::isnan(b)); }
} // namespace

TEST(effects, maths_is_near)
{
    using Make = Node (*)(Graph&, Node);
    using Plain = double (*)(double);
    struct Case
    {
        const char* name;
        Make make;
        Plain plain;
        double error;
    };
    const Case cases[]{
        {"sine", [](Graph& g, const Node x) { return g.sine(x); }, std::sin, 2e-6},
        {"cosine", [](Graph& g, const Node x) { return g.cosine(x); }, std::cos, 2e-6},
        {"power2", [](Graph& g, const Node x) { return g.power2(x); }, std::exp2, 3e-5},
        {"logarithm2", [](Graph& g, const Node x) { return g.logarithm2(g.positive(x)); }, [](const double x) { return std::log2(std::abs(x)); }, 1e-6},
        {"power", [](Graph& g, const Node x) { return g.power(g.positive(x), g.number(1.7f)); },
            [](const double x) { return std::pow(std::abs(x), 1.7); }, 3e-5},
        {"arc_cosine", [](Graph& g, const Node x) { return g.arc_cosine(g.multiply(x, g.number(0.125f))); },
            [](const double x) { return std::acos(x * 0.125); }, 1e-6},
        {"arc_sine", [](Graph& g, const Node x) { return g.arc_sine(g.multiply(x, g.number(0.125f))); },
            [](const double x) { return std::asin(x * 0.125); }, 1e-6},
        {"arc_tangent2", [](Graph& g, const Node x) { return g.arc_tangent2(x, g.number(-2.f)); },
            [](const double x) { return std::atan2(x, -2.0); }, 1e-6},
    };
    const Bench bench;
    for (const Case& c : cases)
        for (const bool native : {false, true})
        {
            const auto found = values(native, [&](Graph& g) { return c.make(g, g.attribute(3, Kind::Float)); });
            for (u32 i = 0; i < page_lanes; ++i)
                CHECK_NEAR(found[i], c.plain(bench.attributes[3 * page_lanes + i]), c.error, "%s of %g", c.name,
                    bench.attributes[3 * page_lanes + i]);
        }
}

// Graphs of random operations over few and many values at once: more than there are registers, too.
TEST(effects, machine_code_is_the_interpreter)
{
    if (!has_native())
        return tests::skip("the processor has no AVX2");
    std::minstd_rand random(17);
    const auto below = [&](const u32 count) { return u32(random() % count); };
    for (u32 round = 0; round < 600; ++round)
    {
        Graph g(Target::Processor);
        std::vector<Node> floats, ints, truths;
        for (u32 i = 0; i < 6; ++i)
            floats.push_back(g.attribute(i, Kind::Float));
        // Every third program is one of pairs: some numbers of its instance are of the one a lane meets.
        const bool meets = round % 3 == 0;
        for (u32 i = 0; i < 4; ++i)
            floats.push_back(meets && i % 2 ? g.told(i, Kind::Float) : g.input(i, Kind::Float));
        for (const float v : {0.3f, -1.7f, 5.f})
            floats.push_back(g.number(v));
        ints.push_back(g.lane());
        ints.push_back(g.whole(77));
        truths.push_back(g.less(floats[0], floats[1]));
        // Recent values more often: long chains, and old ones that have to wait.
        const auto any = [&](const std::vector<Node>& of) { return of[below(3) ? of.size() - 1 - below(u32(std::min<size_t>(of.size(), 20))) : below(u32(of.size()))]; };
        const u32 count = 5 + below(150);
        for (u32 i = 0; i < count; ++i)
            switch (below(28))
            {
            case 0:
            case 1: floats.push_back(g.add(any(floats), any(floats))); break;
            case 2: floats.push_back(g.subtract(any(floats), any(floats))); break;
            case 3:
            case 4: floats.push_back(g.multiply(any(floats), any(floats))); break;
            case 5: floats.push_back(g.divide(any(floats), any(floats))); break;
            case 6: floats.push_back(g.smaller(any(floats), any(floats))); break;
            case 7: floats.push_back(g.larger(any(floats), any(floats))); break;
            case 8: floats.push_back(g.root(g.positive(any(floats)))); break;
            case 9: floats.push_back(g.floor(g.smaller(g.larger(any(floats), g.number(-1e6f)), g.number(1e6f)))); break;
            case 10: truths.push_back(g.less(any(floats), any(floats))); break;
            case 11: truths.push_back(g.less_equal(any(floats), any(floats))); break;
            case 12: truths.push_back(g.int_less(any(ints), any(ints))); break;
            case 13: ints.push_back(g.int_add(any(ints), any(ints))); break;
            case 14: ints.push_back(g.int_subtract(any(ints), any(ints))); break;
            case 15: ints.push_back(g.int_multiply(any(ints), any(ints))); break;
            case 16: ints.push_back(g.int_smaller(any(ints), any(ints))); break;
            case 17: ints.push_back(g.differ(any(ints), any(ints))); break;
            case 18: ints.push_back(g.shift_left(any(ints), below(32))); break;
            case 19: ints.push_back(g.shift_right(any(ints), below(32))); break;
            case 20: ints.push_back(g.shift_right_signed(any(ints), below(32))); break;
            case 21: ints.push_back(g.to_int(any(floats))); break;
            case 22: floats.push_back(g.to_float(any(ints))); break;
            case 23: floats.push_back(g.choose(any(truths), any(floats), any(floats))); break;
            case 24: ints.push_back(g.choose(any(truths), any(ints), any(ints))); break;
            case 25: truths.push_back(g.without(any(truths), any(truths))); break;
            case 26: floats.push_back(g.table(g.both(any(ints), g.whole(31)))); break;
            case 27: floats.push_back(g.minus(any(floats))); break;
            }
        std::vector<Output> outputs;
        for (u32 slot = 0; slot < 3 + below(13); ++slot)
            outputs.push_back({slot, below(4) ? any(floats) : below(3) ? any(ints) : floats[below(6)]});
        const Program program = assemble(g, outputs, any(truths));
        Bench one, other;
        const u32 lanes = 1 + below(meets ? instance_lanes : page_lanes);
        const u64 lives = one.run(program, false, lanes), lives_too = other.run(program, true, lanes);
        CHECK(lives == lives_too, "round %u", round);
        for (u32 slot = 0; slot < 16; ++slot)
            for (u32 i = 0; i < lanes; ++i)
                CHECK(same_bits(one.attributes[slot * page_lanes + i], other.attributes[slot * page_lanes + i]), "round %u, slot %u, lane %u: %g %g",
                    round, slot, i, one.attributes[slot * page_lanes + i], other.attributes[slot * page_lanes + i]);
    }
}

// More values than there are registers wait for their turn, and each of them is read from where it was put away.
TEST(effects, values_wait_their_turn)
{
    if (!has_native())
        return tests::skip("the processor has no AVX2");
    std::minstd_rand random(23);
    const auto below = [&](const u32 count) { return u32(random() % count); };
    for (u32 round = 0; round < 400; ++round)
    {
        Graph g(Target::Processor);
        std::vector<Node> waiting;
        const u32 count = 18 + below(40);
        for (u32 i = 0; i < count; ++i)
            waiting.push_back(g.add(g.multiply(g.attribute(below(16), Kind::Float), g.number(float(i) * 0.37f + 1)), g.attribute(below(16), Kind::Float)));
        const auto take = [&](const bool stays) {
            const u32 at = below(u32(waiting.size()));
            const Node taken = waiting[at];
            if (!stays)
                waiting.erase(waiting.begin() + at);
            return taken;
        };
        std::vector<Node> kept;
        while (waiting.size() > 3)
        {
            const Node a = take(below(3) == 0), b = take(below(3) == 0), c = take(below(3) == 0);
            const Node made = below(3) ? g.add(g.multiply(a, b), c) : below(2) ? g.subtract(a, g.larger(b, c)) : g.divide(a, g.root(g.positive(b)));
            (below(2) ? waiting : kept).push_back(made);
        }
        kept.insert(kept.end(), waiting.begin(), waiting.end());
        std::vector<Output> outputs;
        for (u32 slot = 0; slot < 16; ++slot)
        {
            Node sum = kept[slot % kept.size()];
            for (size_t i = slot + 16; i < kept.size(); i += 16)
                sum = g.larger(sum, kept[i]);
            outputs.push_back({slot, sum});
        }
        const Program program = assemble(g, outputs, no_node);
        Bench one, other;
        one.run(program, false), other.run(program, true);
        u32 wrong = 0;
        for (u32 i = 0; i < 16 * page_lanes; ++i)
            wrong += !same_bits(one.attributes[i], other.attributes[i]);
        CHECK(!wrong, "round %u: %u numbers", round, wrong);
    }
}

TEST(effects, attributes_change_places)
{
    Graph g(Target::Processor);
    const Output outputs[]{{0, g.attribute(1, Kind::Float)}, {1, g.attribute(0, Kind::Float)}, {2, g.attribute(2, Kind::Float)},
        {3, g.attribute(4, Kind::Float)}, {4, g.attribute(5, Kind::Float)}};
    const Program program = assemble(g, outputs, no_node);
    const Bench before;
    for (const bool native : {false, true})
    {
        Bench after;
        after.run(program, native);
        for (const auto& [to, from] : {std::pair(0, 1), std::pair(1, 0), std::pair(2, 2), std::pair(3, 4), std::pair(4, 5), std::pair(5, 5)})
            for (u32 i = 0; i < page_lanes; ++i)
                CHECK(after.attributes[to * page_lanes + i] == before.attributes[from * page_lanes + i], "%d from %d", to, from);
    }
}

namespace
{
std::unique_ptr<Effect> made_of(const std::string_view text, std::vector<Problem>& problems)
{
    Shelf shelf([&](const std::string_view name) -> std::optional<std::string> {
        return name == "test.effect" ? std::optional(std::string(text)) : library_file(name);
    });
    Library library(shelf.standard(problems));
    gather(library, "test.effect", shelf, problems);
    if (std::ranges::any_of(problems, [](const Problem& p) { return !p.warning; }))
        return nullptr;
    return compile(library.files().back()->effects.front(), "test.effect", library, problems);
}

} // namespace

TEST(effects, a_text_becomes_programs)
{
    std::vector<Problem> problems;
    const auto effect = made_of(R"(
use "library/motion.effect"
use "library/life.effect"
use "library/show.effect"
effect fire {
    user.rate = 40
    emitter smoke {
        most = 200
        emitter.update { spawn_rate(per_second = user.rate) }
        particle.spawn {
            particle.lifetime = random(1, 2)
            particle.position += random_in_ball() * 0.3
            particle.velocity = (0, random(1, 2), 0)
            particle.color = (1, 0.5, 0.2, 1)
        }
        particle.update {
            gravity(scale = -0.1)
            drag(amount = 0.5)
            curl_noise(strength = 2, size = 0.7)
            particle.color.a = curve cubic (particle.normalized_age) { 0: 0, 0.2: 1, 1: 0 }
            particle.size = lerp(0.2, 1, particle.normalized_age)
        }
        sprites { texture = "pfx\\pfx_smoke" facing = point }
    }
}
)",
        problems);
    tell(problems);
    CHECK(effect != nullptr);
    if (!effect)
        return;
    const Emitter& smoke = effect->emitters.front();
    const auto names = [](const Layout& layout) {
        std::string all;
        for (const Layout::Entry& entry : layout.entries)
            all += entry.name + " ";
        return all;
    };
    std::printf("particle: %s| %u numbers\n", names(smoke.particle).c_str(), smoke.particle.slots);
    std::printf("instance: %s| %u numbers\n", names(effect->instance).c_str(), effect->instance.slots);
    std::printf("steps: spawn %zu, update %zu, show %zu, instance %zu and %zu\n", smoke.spawn->steps.size(), smoke.update->steps.size(),
        smoke.renderers.front().program->steps.size(), effect->start->steps.size(), effect->update->steps.size());
}

TEST(effects, an_effect_lives_and_ends)
{
    Stage_of stage(std::string(uses) + R"(
effect fountain {
    user.rate = 50
    emitter drops {
        emitter.update { life_cycle(loops = once, duration = 4) spawn_rate(per_second = user.rate) }
        particle.spawn { particle.lifetime = 1  particle.velocity = (0, 5, 0) }
        particle.update { gravity() }
        sprites { }
    }
}
effect burst {
    emitter sparks {
        most = 1000
        emitter.update { life_cycle(loops = once, duration = 0.5) spawn_burst(count = 300, at = 0.1) }
        particle.spawn { particle.lifetime = random(0.5, 1) particle.velocity = random_direction() * 3 }
        sprites { }
    }
}
)");
    const Handle fountain = stage.player.play("fountain", {});
    CHECK(stage.player.is_playing(fountain));
    stage.run(2);
    CHECK_NEAR(float(stage.player.particles_of(fountain)), 50.f, 2.f, "particles after two seconds");
    const Box box = stage.player.bounds_of(fountain);
    // Thrown up at five metres a second for a second: a metre and a quarter high, and half of a sprite more.
    CHECK_NEAR(box.greatest.y, 1.2755f + 0.7072f, 0.05f);
    const float rate = 100;
    CHECK(stage.player.set(fountain, "rate", {&rate, 1}));
    stage.run(1.5f);
    CHECK_NEAR(float(stage.player.particles_of(fountain)), 100.f, 3.f, "particles at twice the rate");
    stage.run(2);
    CHECK(!stage.player.is_playing(fountain));

    const Handle burst = stage.player.play("burst", {});
    stage.run(0.05f);
    CHECK(stage.player.particles_of(burst) == 0);
    stage.run(0.2f);
    CHECK(stage.player.particles_of(burst) == 300, "%u", stage.player.particles_of(burst));
    stage.run(0.55f);
    const u32 later = stage.player.particles_of(burst);
    CHECK(later > 60 && later < 240, "%u", later);
    stage.run(1);
    CHECK(!stage.player.is_playing(burst));
    CHECK(stage.player.count().instances == 0);
}

TEST(effects, particles_answer_events_and_play_effects)
{
    Stage_of stage(std::string(uses) + R"(
channel noise { position = (0, 0, 0) loudness = 1 }
effect rain {
    emitter drops {
        emitter.update { life_cycle(loops = once, duration = 1) spawn_burst(count = 10) }
        particle.spawn { particle.lifetime = 5 particle.position = (particle.id, 2, 0) particle.velocity = (0, -4, 0) }
        particle.update {
            let next = particle.position + particle.velocity * engine.dt
            let found = ray(particle.position, next)
            if found.hit {
                event(hit, position = found.position)
                event(noise, position = found.position, loudness = 3)
                play("ring", position = found.position)
                kill()
            }
        }
        sprites { }
    }
    emitter splashes {
        on hit of drops (count = 4) { particle.position = event.position particle.lifetime = 0.5 }
        sprites { }
    }
}
effect ring {
    emitter one {
        emitter.update { life_cycle(loops = once, duration = 0.2) spawn_burst(count = 1) }
        particle.spawn { particle.lifetime = 0.3 }
        sprites { }
    }
}
effect ear {
    emitter heard {
        on noise of world { particle.position = event.position particle.size = event.loudness particle.lifetime = 10 }
        sprites { }
    }
}
)");
    const Handle ear = stage.player.play("ear", {});
    u32 told = 0;
    float loudness = 0;
    stage.player.listen(Ear::Script, [&](const Heard& heard) {
        ++told;
        loudness = heard.numbers[heard.record->find("loudness")->slot];
    });
    const Handle rain = stage.player.play("rain", {});
    stage.run(0.4f);
    CHECK(stage.player.particles_of(rain) == 10);
    stage.run(0.2f);
    CHECK(stage.player.particles_of(rain) == 40, "%u", stage.player.particles_of(rain));
    CHECK(stage.player.count().instances == 12, "%u", stage.player.count().instances);
    CHECK(told == 10);
    CHECK_NEAR(loudness, 3.f, 0.f);
    CHECK(stage.player.particles_of(ear) == 10);
    CHECK_NEAR(stage.player.bounds_of(ear).greatest.x, 9.f + 3 * 0.7072f, 0.01f);
    stage.run(2);
    CHECK(stage.player.count().instances == 1);
}

TEST(effects, limits_are_kept)
{
    Stage_of stage(std::string(uses) + R"(
kind small { most = 3 }
effect near {
    distance = 50
    most = 2
    emitter one { emitter.update { spawn_rate(per_second = 60) } particle.spawn { particle.lifetime = 0.5 } sprites { } }
}
effect sleeper {
    distance = 50
    culled = sleep
    emitter one { emitter.update { spawn_rate(per_second = 60) } particle.spawn { particle.lifetime = 0.5 } sprites { } }
}
effect a { kind = small emitter one { emitter.update { spawn_rate() } sprites { } } }
effect b { kind = small emitter one { emitter.update { spawn_rate() } sprites { } } }
effect steps { tick = 0.05 emitter one { emitter.update { spawn_rate(per_second = 60) } particle.spawn { particle.lifetime = 0.5 } sprites { } } }
)");
    const auto at = [](const float x) { return Start{.place = {.position = {x, 0, 0}}}; };
    Player& player = stage.player;
    CHECK(!player.play("near", at(60)));
    const Handle first = player.play("near", at(40)), second = player.play("near", at(10));
    CHECK(player.is_playing(first) && player.is_playing(second));
    CHECK(!player.play("near", at(45)));
    const Handle third = player.play("near", at(5));
    CHECK(player.is_playing(third) && player.is_stopping(first) && !player.is_stopping(second));

    const Handle sleeper = player.play("sleeper", at(60));
    stage.run(1);
    CHECK(player.particles_of(sleeper) == 0 && player.count().asleep == 1);
    player.place(sleeper, {.position = {20, 0, 0}});
    stage.run(1);
    CHECK_NEAR(float(player.particles_of(sleeper)), 30.f, 2.f);

    CHECK(player.play("a", {}) && player.play("b", {}) && player.play("a", {}));
    CHECK(!player.play("b", at(1)));

    const Handle steps = player.play("steps", {});
    stage.run(1, 1.f / 144.f);
    CHECK_NEAR(float(player.particles_of(steps)), 30.f, 3.f);
}

// Particles that nothing asks for their place are where the effect is, and not in the middle of the level.
TEST(effects, a_box_without_places)
{
    Stage_of stage(std::string(uses) + R"(
effect keeper {
    emitter holds {
        most = 1 ages = false motion = none
        emitter.update { spawn(count = system.age <= engine.dt * 1.5 ? int(1) : int(0)) }
        particle.update { if engine.stopping { kill() } }
    }
}
)");
    Start start;
    start.place.position = {200, 10, -300};
    const Handle keeper = stage.player.play("keeper", start);
    stage.run(0.5f);
    CHECK(stage.player.particles_of(keeper) == 1);
    const Box box = stage.player.bounds_of(keeper);
    CHECK_NEAR(box.least.x, 200.f, 0.01f);
    CHECK_NEAR(box.greatest.z, -300.f, 0.01f);
}

TEST(effects, one_that_has_been_there_for_long)
{
    Stage_of stage(std::string(uses) + R"(
effect smoke {
    warm = 3
    emitter one { emitter.update { spawn_rate(per_second = 60) } particle.spawn { particle.lifetime = 2 } sprites { } }
}
effect puff {
    warm = 1
    warm_tick = 0.25
    most = 2
    yields = oldest
    emitter one { bounds = 7 emitter.update { spawn_rate(per_second = 8) } particle.spawn { particle.lifetime = 10 } sprites { } }
}
)");
    const auto at = [](const float x) { return Start{.place = {.position = {x, 0, 0}}}; };
    Player& player = stage.player;
    const Handle smoke = player.play("smoke", {});
    player.tick({.dt = 1 / 60.f});
    // The first frame shows what two seconds have brought, and the next ones go on from there.
    CHECK_NEAR(float(player.particles_of(smoke)), 120.f, 6.f);
    stage.run(1);
    CHECK_NEAR(float(player.particles_of(smoke)), 120.f, 6.f);

    const Handle first = player.play("puff", at(1));
    player.tick({.dt = 1 / 60.f});
    CHECK_NEAR(float(player.particles_of(first)), 8.f, 1.f);
    const Box bounds = player.bounds_of(first);
    CHECK_NEAR(bounds.greatest.x, 8.f, 0.001f);
    CHECK_NEAR(bounds.least.y, -7.f, 0.001f);
    const Handle second = player.play("puff", at(2));
    player.tick({.dt = 1 / 60.f});
    // The new one is the farthest, and still the one that has played longest goes.
    const Handle third = player.play("puff", at(100));
    CHECK(player.is_playing(third) && player.is_stopping(first) && !player.is_stopping(second));

    const Inspector inspector(player);
    const std::vector<Standing> all = inspector.standings();
    CHECK(all.size() == 2);
    for (const Standing& one : all)
        CHECK(one.name == "smoke" ? one.instances == 1 && one.particles == player.particles_of(smoke) : one.name == "puff" && one.instances == 3);
    const std::vector<InstanceView> views = inspector.instances("smoke");
    CHECK(views.size() == 1 && views[0].handle == smoke && views[0].emitters.size() == 1 && views[0].emitters[0].living == player.particles_of(smoke));
    bool met = false;
    for (const AttributeView& one : inspector.attributes(smoke, 0))
        if (one.name == "particle.age")
        {
            met = true;
            CHECK(one.least[0] >= 0 && one.greatest[0] <= 2.05f);
            CHECK_NEAR(one.mean[0], 1.f, 0.05f);
        }
    CHECK(met);
}

TEST(effects, files_of_numbers)
{
    std::string why;
    // Two by two, the lowest row first: black and red under green and white.
    std::string picture("\0\0\2\0\0\0\0\0\0\0\0\0\2\0\2\0\x18\0", 18);
    picture += std::string("\0\0\0\0\0\xff\0\xff\0\xff\xff\xff", 12);
    const auto dots = read_picture(picture, why);
    CHECK(dots && dots->size[0] == 2 && dots->size[1] == 2);
    CHECK(dots && dots->numbers[0] == 0 && dots->numbers[1] == 1 && dots->numbers[3] == 1 && dots->numbers[4] == 1);
    // The same in runs, the upper row first.
    std::string runs("\0\0\xa\0\0\0\0\0\0\0\0\0\2\0\2\0\x18\x20", 18);
    runs += std::string("\x81\1\2\3\1\0\0\xff\xff\0\0", 11);
    const auto packed = read_picture(runs, why);
    CHECK(packed && packed->numbers[0] == packed->numbers[1] && packed->numbers[2] == 1 && packed->numbers[3] == 0 && packed->numbers[11] == 1);
    CHECK(!read_picture("nothing", why) && !read_picture(std::string_view(picture).substr(0, 24), why));
    const auto swirl = read_field("2,2,2,\n-1,-1,-1,\n1,1,1,\n0,0,0,\n8,0,0,\n0,0,0,\n8,0,0,\n0,0,4,\n8,0,4,\n0,0,4,\n8,0,4\n", why);
    CHECK(swirl && swirl->numbers[1] == 8 && swirl->numbers[2 * 8 + 4] == 4);
    CHECK(!read_field("2,2,2,-1,-1,-1,1,1,1,0,0", why) && !read_field("1,2,2,-1,-1,-1,1,1,1", why));

    Stage_of stage(std::string(uses) + R"(
effect sampled {
    emitter one {
        motion = none
        emitter.update { spawn_burst(count = 1) }
        particle.spawn { particle.lifetime = 100 particle.color = picture("dots.tga", (0.5 + float(particle.id), 0.5)) particle.position = field("swirl.fga", (0.5, 0, 0)) }
        sprites { }
    }
    emitter two {
        motion = none
        emitter.update { spawn_burst(count = 1) }
        // A place that is not known beforehand.
        particle.spawn {
            particle.lifetime = 100
            let off = float(particle.id)
            particle.color = picture("dots.tga", (0.99 - off, 0.01))
            particle.position = field("swirl.fga", (0.5, 0, 1.5 + off))
        }
        sprites { }
    }
}
)",
        {{"dots.tga", picture}, {"swirl.fga", "2,2,2,-1,-1,-1,1,1,1,0,0,0,8,0,0,0,0,0,8,0,0,0,0,4,8,0,4,0,0,4,8,0,4"}});
    const Emitter& still = stage.effects.at("sampled")->emitters[0];
    CHECK(std::bit_cast<float>(still.place[0].bits) == 6 && std::bit_cast<float>(still.place[2].bits) == 2);
    const Handle one = stage.player.play("sampled", {});
    stage.run(0.1f);
    const std::array<std::array<float, 4>, 2> colours{{{0.5f, 0.5f, 0.25f, 1}, {1, 1, 1, 1}}};
    u32 met = 0;
    for (u32 emitter = 0; emitter < 2; ++emitter)
        for (const AttributeView& view : Inspector(stage.player).attributes(one, emitter))
            if (const bool is_colour = view.name == "particle.color"; is_colour || view.name == "particle.position")
            {
                ++met;
                for (u32 i = 0; i < view.type.width; ++i)
                    CHECK_NEAR(view.mean[i], is_colour ? colours[emitter][i] : 0.f, 0.001f);
            }
    // What came out as a constant is not kept.
    CHECK(met == 3);
}

TEST(effects, particles_hold_to_a_body)
{
    // A ball that moves along x.
    struct Ball final : Body
    {
        float at = 0;
        void feel(const Question& question) const override
        {
            for (u32 lane = 0; lane < question.lanes; ++lane)
            {
                const float turn = question.arguments[0][lane] * PI_MUL_2;
                const float answers[]{at + std::cos(turn), std::sin(turn), 0, std::cos(turn), std::sin(turn), 0, 3, 0, 0};
                for (u32 i = 0; i < std::size(answers); ++i)
                    if (question.answers[i])
                        question.answers[i][lane] = answers[i];
            }
        }
    };
    Stage_of stage(std::string(uses) + R"(
effect burning {
    emitter one {
        emitter.update { spawn_burst(count = 200) }
        particle.spawn { particle.lifetime = 100 particle.pick = random(0, 1) }
        particle.update { particle.position = on_body(particle.pick).position particle.velocity = on_body(particle.pick).velocity }
        sprites { }
    }
}
effect plain { emitter one { emitter.update { spawn_burst() } sprites { } } }
)");
    CHECK(stage.effects.at("burning")->asks_body && !stage.effects.at("plain")->asks_body);
    const auto ball = std::make_shared<Ball>();
    const Handle on_ball = stage.player.play("burning", {.body = ball});
    const Handle alone = stage.player.play("burning", {.place = {.position = {5, 6, 7}}});
    ball->at = 10;
    stage.run(0.2f);
    for (const AttributeView& view : Inspector(stage.player).attributes(on_ball, 0))
        if (view.name.ends_with("position"))
        {
            // A step of its velocity ahead of the ball.
            CHECK(view.least[0] >= 9 && view.greatest[0] <= 11.1f && view.greatest[1] <= 1);
            CHECK_NEAR(view.mean[0], 10.f, 0.2f);
        }
    for (const AttributeView& view : Inspector(stage.player).attributes(alone, 0))
        if (view.name.ends_with("position"))
            CHECK(view.least[1] == 6 && view.greatest[1] == 6);
}

TEST(effects, particles_come_from_a_model)
{
    CMemoryWriter file;
    file.open_chunk(OGF_CHILDREN);
    file.open_chunk(0);
    file.open_chunk(OGF_VERTICES);
    file.w_u32(0x112);
    file.w_u32(6);
    // One triangle with three times the area of the other.
    for (const Fvector2 corner : {Fvector2{0, 0}, Fvector2{3, 0}, Fvector2{0, 1}, Fvector2{10, 0}, Fvector2{11, 0}, Fvector2{10, 1}})
        for (const float number : {corner.x, corner.y, 7.f, 0.f, 0.f, 1.f, 0.f, 0.f})
            file.w_float(number);
    file.close_chunk();
    file.open_chunk(OGF_INDICES);
    file.w_u32(6);
    for (const u16 index : {0, 1, 2, 3, 4, 5})
        file.w_u16(index);
    file.close_chunk();
    file.close_chunk();
    file.close_chunk();
    Stage_of stage(std::string(uses) + R"(
effect sparks {
    emitter one {
        emitter.update { spawn_burst(count = 4000) }
        most = 4000
        particle.spawn {
            particle.lifetime = 100
            place_on_model(model = "two.ogf")
            particle.first = particle.position.x < 5 ? 1 : 0
            particle.outside = particle.position.x + particle.position.y * 3 > 3.001 && particle.position.x < 5 ? 1 : 0
        }
        particle.update { agent.first = agent.first agent.outside = agent.outside }
        sprites { }
    }
}
)", {{"two.ogf", {reinterpret_cast<const char*>(file.pointer()), file.size()}}});
    const Handle one = stage.player.play("sparks", {});
    stage.run(0.1f);
    u32 met = 0;
    for (const AttributeView& view : Inspector(stage.player).attributes(one, 0))
    {
        const bool is_place = view.name.ends_with("position"), is_first = view.name.ends_with(".first"), is_outside = view.name.ends_with(".outside");
        met += is_place || is_first || is_outside;
        CHECK(!is_place || (std::abs(view.least[2] - 7) < 1e-5f && std::abs(view.greatest[2] - 7) < 1e-5f));
        CHECK(!is_first || std::abs(view.mean[0] - 0.75f) < 0.03f, "%f of them on the large one", view.mean[0]);
        CHECK(!is_outside || view.greatest[0] == 0);
    }
    CHECK(met == 3, "%u", met);
}

TEST(effects, many_play_at_once)
{
    Stage_of stage(std::string(uses) + R"(
effect smoke {
    lod = false
    emitter one {
        emitter.update { spawn_rate(per_second = 40) }
        particle.spawn {
            particle.lifetime = random(1, 2)
            particle.position += random_in_ball() * 0.3
            particle.velocity = (0, random(1, 2), 0)
        }
        particle.update {
            gravity(scale = -0.1)
            drag(amount = 0.5)
            particle.color.a = curve cubic (particle.normalized_age) { 0: 0, 0.2: 1, 1: 0 }
            particle.size = lerp(0.2, 1, particle.normalized_age)
        }
        sprites { }
    }
}
)");
    for (u32 i = 0; i < 1000; ++i)
        stage.player.play("smoke", {.place = {.position = {float(i % 32) * 4, 0, float(i / 32) * 4}}, .seed = i + 1});
    stage.run(2);
    float spent = 0;
    for (u32 i = 0; i < 60; ++i)
    {
        stage.player.tick({.dt = 1.f / 60.f});
        spent += stage.player.count().milliseconds;
    }
    const PlayerCount& count = stage.player.count();
    CHECK(count.instances == 1000);
    CHECK_NEAR(float(count.particles), 60000.f, 1500.f);
    std::printf("a thousand effects, %u particles: %.3f ms a frame\n", count.particles, spent / 60);
}

TEST(effects, columns_are_the_same_at_every_level)
{
    std::mt19937 dice(7);
    alignas(64) float columns[25 * page_lanes];
    for (float& number : columns)
    {
        const u32 kind = dice() % 8;
        number = kind == 0 ? 0.f : kind == 1 ? -1.f / float(1 + dice() % 4096) * 1e-5f : kind == 2 ? std::ldexp(float(s32(dice())), -20) : float(s32(dice())) * 1e-9f;
    }
    for (const u32 lanes : {1u, 7u, 8u, 33u, 64u})
    {
        std::vector<Record> made[2];
        std::vector<u32> keys[2];
        float boxes[2][6], greatest[2];
        u32 at = 0;
        for (const simd::Level level : {simd::Level::Base, simd::Level::Avx2})
        {
            if (level > simd::level())
                tests::skip("the processor has no AVX2");
            const ColumnKernels& kernels = simd::effects_columns.at(level);
            made[at].resize(page_lanes + 8);
            keys[at].resize(page_lanes + 8);
            kernels.pack(columns, page_lanes, lanes, cells_of(Shown::Sprites).data(), cells_in_record, 5, made[at][0].cells.data());
            const float way[]{0.3f, -0.5f, 0.8f, 0.1f};
            kernels.depths(columns, columns + page_lanes, columns + page_lanes * 2, lanes, way, keys[at].data());
            std::ranges::fill(boxes[at], 0.f);
            kernels.widen(columns, columns + page_lanes, columns + page_lanes * 2, lanes, boxes[at]);
            greatest[at] = kernels.greatest(columns, lanes, 0);
            ++at;
        }
        CHECK(std::memcmp(made[0].data(), made[1].data(), lanes * sizeof(Record)) == 0, "%u lanes", lanes);
        CHECK(std::memcmp(keys[0].data(), keys[1].data(), lanes * sizeof(u32)) == 0, "%u lanes", lanes);
        CHECK(std::memcmp(boxes[0], boxes[1], sizeof(boxes[0])) == 0 && greatest[0] == greatest[1], "%u lanes", lanes);
        for (u32 lane = 0; lane < lanes; ++lane)
        {
            const float color = columns[9 * page_lanes + lane];
            CHECK_NEAR(half_of(made[0][lane].cells[4] & 0xffff), std::clamp(color, -65504.f, 65504.f), std::max(std::abs(color) * 0.0005f, 3e-8f));
        }
    }
}

TEST(effects, who_is_near_is_found)
{
    std::mt19937 dice(11);
    std::uniform_real_distribution<float> metres(-3, 3);
    alignas(64) float theirs[3][page_lanes], mine[3][instance_lanes];
    for (auto& column : theirs)
        std::ranges::generate(column, [&] { return metres(dice); });
    for (auto& column : mine)
        std::ranges::generate(column, [&] { return metres(dice); });
    const float* const from[]{mine[0], mine[1], mine[2]};
    const float* const columns[]{theirs[0], theirs[1], theirs[2]};
    for (const simd::Level level : {simd::Level::Base, simd::Level::Avx2, simd::Level::Avx512})
        for (const u32 lanes : {1u, 7u, 16u, 33u, 64u})
        {
            if (level > simd::level())
                continue;
            u64 found[instance_lanes]{};
            simd::effects_columns.at(level).reached(from, instance_lanes, columns, lanes, 2, found);
            for (u32 point = 0; point < instance_lanes; ++point)
                for (u32 lane = 0; lane < 64; ++lane)
                {
                    const Fvector here{mine[0][point], mine[1][point], mine[2][point]}, there{theirs[0][lane], theirs[1][lane], theirs[2][lane]};
                    CHECK((found[point] >> lane & 1) == (lane < lanes && here.distance_to(there) <= 2), "point %u, lane %u of %u", point, lane, lanes);
                }
        }
}

// Hundreds in no order at all: everyone meets exactly those who are near, and none of them twice.
TEST(effects, everyone_in_a_crowd_meets_who_is_near)
{
    Stage_of stage(std::string(uses) + R"(
effect crowd {
    emitter e {
        ages = false motion = none
        emitter.update { spawn(count = emitter.age <= engine.dt * 1.5 ? int(700) : int(0)) }
        particle.spawn { particle.position = (random(20), random(2), random(20)) particle.velocity = (0, 0, 0) particle.met = 0 }
        particle.update { particle.met = 0 }
        stage near (pairs = 1.5) { particle.met += 1 }
        sprites { by = show_met }
    }
}
module show_met { code { record.position = particle.position record.along = (1, 0, 0) record.across = (0, 1, 0) record.color = (particle.met, 1, 1, 1) } }
)");
    stage.player.play("crowd", {});
    for (u32 i = 0; i < 6; ++i)
        stage.run(1 / 60.f);
    Show show;
    show.make(stage.player, {});
    const auto records = show.records(Shown::Sprites).first(700);
    const auto place = [&](const Record& record) { return Fvector{std::bit_cast<float>(record.cells[0]), std::bit_cast<float>(record.cells[1]), std::bit_cast<float>(record.cells[2])}; };
    u32 wrong = 0;
    for (const Record& record : records)
    {
        u32 met = 0;
        for (const Record& other : records)
            met += &other != &record && place(record).distance_to(place(other)) < 1.5f;
        wrong += half_of(record.cells[4] & 0xffff) != float(met);
    }
    CHECK(!wrong, "%u of the crowd have met others than those who are near", wrong);
}

TEST(effects, what_is_drawn)
{
    Stage_of stage(std::string(uses) + R"(
effect dots {
    emitter one {
        emitter.update { spawn_burst(count = 100) }
        particle.spawn { particle.lifetime = 100 particle.position += (0, 0, 10 + (particle.id * 37) % 100) particle.size = (2, 4) particle.color = (0.5, 2, 1, 0.25) }
        sprites { visible = particle.position.z < 60 }
        light { radius = 3 intensity = 2 }
    }
}
effect trail {
    emitter line {
        emitter.update { spawn_burst(count = 9) }
        particle.spawn {
            particle.lifetime = 100
            particle.ribbon = particle.id % 2
            particle.ribbon_order = -particle.id
            particle.position = (particle.id * 0.5, particle.ribbon, 5)
        }
        ribbon { width = 0.1 tiles = 2 mapped = metre steps = 2 }
    }
}
)");
    Viewer viewer;
    viewer.sides_count = 1;
    viewer.sides[0].n = {0, 0, 1};
    viewer.sides[0].d = 0;
    // A shadow that falls into sight from behind the side, one that ends short of it and one that goes away from it.
    const Box behind{{-1, -1, -12}, {1, 1, -10}};
    CHECK(!viewer.sees(behind) && !viewer.sees_shadow(behind), "no light, no shadow");
    viewer.shadows = {0, -5, 20};
    CHECK(!viewer.sees(behind) && viewer.sees_shadow(behind));
    viewer.shadows = {0, -5, 9};
    CHECK(!viewer.sees_shadow(behind));
    viewer.shadows = {0, -5, -20};
    CHECK(!viewer.sees_shadow(behind));
    viewer.shadows = {};
    stage.player.play("dots", {});
    stage.player.play("trail", {});
    stage.player.play("dots", {.place = {.position = {0, 0, -500}}});
    for (u32 i = 0; i < 3; ++i)
        stage.player.tick({.dt = 0.01f, .viewer = viewer});
    Show show;
    show.make(stage.player, viewer);
    const auto dots = show.drawn(Shown::Sprites);
    CHECK(dots.size() == 1, "%zu, %u particles", dots.size(), stage.player.count().particles);
    if (dots.empty())
        return;
    CHECK(dots[0].count == 50, "%u", dots[0].count);
    const auto records = show.records(Shown::Sprites);
    for (u32 i = 0; i < 50; ++i)
    {
        const Record& record = records[i];
        CHECK_NEAR(cell(record, 2), float(59 - i), 0.f, "the farthest first");
        CHECK_NEAR(half_of(record.cells[6] & 0xffff), 1.f, 0.f);
        CHECK_NEAR(half_of(record.cells[8] >> 16), 2.f, 0.f);
        CHECK_NEAR(half_of(record.cells[4] >> 16), 2.f, 0.f);
    }
    const auto lights = show.drawn(Shown::Light);
    CHECK(lights.size() == 1 && lights[0].count == 100);
    CHECK_NEAR(cell(show.records(Shown::Light)[0], 3), 3.f, 0.f);
    CHECK_NEAR(cell(show.records(Shown::Light)[0], 5), 1.f, 0.f);

    const auto lines = show.drawn(Shown::Ribbon);
    CHECK(lines.size() == 1 && lines[0].count == (4 + 3) * 2, "%u", lines[0].count);
    const auto points = show.records(Shown::Ribbon);
    CHECK_NEAR(cell(points[0], 0), 4.f, 0.f);
    CHECK_NEAR(cell(points[4], 0), 0.f, 0.f);
    CHECK_NEAR(cell(points[4], 10), 8.f, 1e-5f, "two for a metre");
    CHECK_NEAR(cell(points[5], 0), 3.5f, 0.f);
    CHECK(show.quads()[0].begins && !show.quads()[0].ends && show.quads()[7].ends && show.quads()[8].begins && show.quads()[8].point == 5);
}

// What a particle plays goes where the particle goes and lives out its life when the particle is gone.
TEST(effects, particles_carry_effects)
{
    Stage_of stage(std::string(uses) + R"(
effect trail {
    emitter puffs {
        ages = false motion = none
        emitter.update { spawn(count = 1) }
        particle.spawn { particle.position = engine.position particle.left = 0.2 }
        particle.update { particle.left -= engine.dt if particle.left <= 0 { kill() } }
        sprites { }
    }
}
effect rocket {
    emitter body {
        ages = false motion = none
        emitter.update { spawn(count = emitter.age <= engine.dt * 1.5 ? int(1) : int(0)) }
        particle.spawn { particle.position = engine.position particle.time = 0 particle.trail = play("trail", position = particle.position) }
        particle.update {
            particle.time += engine.dt
            particle.position += (0, 10, 0) * engine.dt
            carry(particle.trail, position = particle.position)
            if particle.time > 1 { end(particle.trail) kill() }
        }
        sprites { }
    }
}
)");
    const Handle rocket = stage.player.play("rocket", {});
    stage.run(0.5f);
    CHECK(stage.player.count().effects == 2 && stage.player.count().instances == 2, "%u of %u", stage.player.count().instances, stage.player.count().effects);
    CHECK_NEAR(stage.player.bounds_of(rocket).greatest.y, 5.3, 0.6); // with the size of a particle
    Show show;
    show.make(stage.player, {});
    float highest = 0;
    for (const Record& record : show.records(Shown::Sprites))
        highest = std::max(highest, std::bit_cast<float>(record.cells[1]));
    CHECK_NEAR(highest, 4.8, 0.5);
    const auto particles = [&] { return stage.player.count().particles; };
    CHECK(particles() > 8 && particles() < 20, "%u", particles());

    stage.run(0.6f);
    CHECK(particles() > 0, "the trail is gone at once");
    stage.run(0.5f);
    CHECK(particles() == 0, "%u are left of the trail", particles());

    // Nobody stands by an effect whose carrier was taken away.
    const Handle second = stage.player.play("rocket", {});
    stage.run(0.3f);
    stage.player.remove(second);
    stage.run(0.5f);
    CHECK(particles() == 0, "%u outlive their carrier", particles());
}

// The game is told of a sound once when it begins, then every tick where it is, and that it ends.
TEST(effects, particles_are_heard)
{
    Stage_of stage(std::string(uses) + R"(
effect bee {
    emitter body {
        space = local
        emitter.update { spawn_burst(count = 1) }
        particle.spawn {
            particle.lifetime = 100
            particle.position = (0, 1, 0)
            particle.time = 0
            particle.hum = sound("insects\hum", volume = 0.5, repeats = true)
            sound("insects\start", position = (0, 2, 0))
        }
        particle.update {
            particle.time += engine.dt
            carry(particle.hum, volume = 0.75, pitch = 1 + particle.time)
            if particle.time > 0.5 { end(particle.hum) kill() }
        }
        sprites { }
    }
}
)");
    const Handle bee = stage.player.play("bee", {.place = {.position = {10, 0, 0}}});
    u32 begun = 0, followed = 0, ended = 0, hum = 0;
    for (u32 tick = 0; tick < 60; ++tick)
    {
        stage.run(1 / 60.f);
        for (const Sounding& it : stage.player.sounds())
        {
            CHECK(it.whose == bee);
            if (it.deed == Played::Deed::Begins)
            {
                ++begun;
                const bool is_hum = it.name == "insects\\hum";
                CHECK(it.repeats == is_hum && (it.ticket != 0) == is_hum);
                CHECK(it.position.distance_to({10, is_hum ? 1.f : 2.f, 0}) < 1e-4f && it.volume == (is_hum ? 0.5f : 1.f) && it.pitch == 1);
                hum = is_hum ? it.ticket : hum;
            }
            else
            {
                CHECK(it.ticket == hum);
                followed += it.deed == Played::Deed::Follows;
                ended += it.deed == Played::Deed::Ends;
                CHECK(it.deed == Played::Deed::Ends || (it.volume == 0.75f && it.pitch > 1 && it.position.distance_to({10, 1, 0}) < 1e-4f));
            }
        }
    }
    CHECK(begun == 2 && ended == 1 && followed > 25 && followed < 36, "%u %u %u", begun, followed, ended);
}

// Cells know where they are and who is beside them, a pass reads the others as they were, and what lies between the
// cells is what their numbers make.
TEST(effects, cells_of_a_grid)
{
    Stage_of stage(std::string(uses) + R"(
effect field_of_cells {
    grid air {
        cells = (12, 8, 20)
        extent = (6, 4, 10)
        cell.spawn {
            cell.slope = cell.position.x * 2 + cell.position.y * 3 - cell.position.z
            cell.number = cell.index.x + 100 * cell.index.y + 10000 * cell.index.z
            cell.wrong = 0
            cell.sum = 1
        }
        stage look {
            let right = beside(number, 1, 0, 0) - cell.number
            let below = beside(number, 0, -1, 0) - cell.number
            let behind = cell_at(number, cell.index.x, cell.index.y, cell.index.z + 1) - cell.number
            cell.wrong += abs(right - (cell.index.x < 11 ? 1 : 0)) + abs(below + (cell.index.y > 0 ? 100 : 0)) + abs(behind - (cell.index.z < 19 ? 10000 : 0))
        }
        // One after the other each cell takes over its neighbour's number: as many times as it is told.
        stage move (repeat = 3) { cell.number = beside(number, 1) }
        stage add (repeat = 4) { cell.sum += stage.turn }
        sprites { sort = none material = (cell.wrong, cell.sum, 0, 0) }
    }
    emitter probes {
        ages = false motion = none
        emitter.update { spawn_burst(count = 50) }
        particle.spawn {
            particle.position = engine.position + random((-2.5, -1.5, -4.5), (2.5, 1.5, 4.5))
            particle.there = 0
            particle.slope = 0
        }
        particle.update {
            let there = sample(air.slope, particle.position)
            let least = sample(air.slope, particle.position, held = -1000)
            let most = sample(air.slope, particle.position, held = 1000)
            particle.there = sample(air.slope, particle.position, held = there) + (most - least > 0.5 * 2 + 0.5 * 3 + 0.5 + 0.01 ? 100 : 0) + (least > there || most < there ? 100 : 0)
            let at = particle.position - engine.position
            particle.slope = at.x * 2 + at.y * 3 - at.z + engine.position.x * 2
        }
        sprites { sort = none material = (particle.there - particle.slope, 0, 0, 0) }
    }
}
)");
    const Handle field = stage.player.play("field_of_cells", {.place = {.position = {5, 0, 0}}});
    stage.run(1 / 60.f);
    Show show;
    show.make(stage.player, {});
    const auto drawn = show.drawn(Shown::Sprites);
    const auto records = show.records(Shown::Sprites);
    CHECK(drawn.size() == 2 && drawn[0].count == 12 * 8 * 20 && drawn[1].count == 50, "%zu", drawn.size());
    float wrong = 0, sum = 0;
    Box box;
    for (const Record& record : records.subspan(drawn[0].first, drawn[0].count))
    {
        wrong = std::max(wrong, record.half(12, 0));
        sum = std::max(sum, std::abs(record.half(12, 1) - 7));
        box.add(record.place());
    }
    CHECK(wrong == 0 && sum == 0, "%f %f", wrong, sum);
    CHECK(box.least.distance_to({5 - 2.75f, -1.75f, -4.75f}) < 1e-4f && box.greatest.distance_to({5 + 2.75f, 1.75f, 4.75f}) < 1e-4f);
    stage.run(0.1f);
    show.make(stage.player, {});
    for (const Record& record : show.records(Shown::Sprites).subspan(show.drawn(Shown::Sprites)[1].first, 50))
        wrong = std::max(wrong, std::abs(record.half(12, 0)));
    CHECK(wrong < 2e-3f, "%f", wrong);
    stage.player.stop(field);
    stage.player.remove(field);
}

// What particles pour stays what it was in all, wherever they are and whichever way the grid is turned, and a pass finds
// it once. A solver's functions know the numbers by the names they have been given.
TEST(effects, cells_are_poured_into)
{
    Stage_of stage(std::string(uses) + R"(
function around(text of) { return (beside(of, 1, 0) + beside(of, -1, 0) + beside(of, 0, 0, 1) + beside(of, 0, 0, -1)) / 4 }
module even_out {
    stages cell.update
    input float share = 0.5
    code { cell.mass = lerp(cell.mass, around(mass), share) }
}
effect pond {
    grid open {
        cells = (8, 8)
        extent = (8, 8)
        edge = nothing
        cell.spawn { cell.one = 1 }
    }
    grid water {
        space = local
        cells = (32, 16)
        extent = (8, 4)
        edge = wrap
        cell.spawn {
            cell.mass = 0
            cell.flow = (0, 0, 0)
            cell.seen = 0
        }
        stage take {
            cell.mass += cell.poured.mass
            cell.flow += cell.poured.flow
            cell.seen = 0
        }
        // One colour after the other, each seeing what the other has just become.
        stage colours (repeat = 2, in_place = true) {
            cell.seen = (cell.index.x + cell.index.z + stage.turn) % 2 < 0.5 ? 1 + beside(seen, 1, 0) : cell.seen
        }
        stage spread (repeat = 5) { even_out() }
        sprites { sort = none material = (cell.mass, cell.flow.x, cell.flow.y, cell.seen) }
    }
    emitter drops {
        ages = false motion = none
        emitter.update { spawn_burst(count = 300) }
        particle.spawn {
            let off = random((-1.5, 0, -1.5), (1.5, 0, 1.5))
            particle.position = engine.position + off
            particle.share = sample(open.one, particle.position + (off.x + 3, 0, 0)) - saturate(1.5 - off.x * 2)
            pour(water.mass, 0.25, particle.position)
            pour(water.flow, (8, -16, 0) / 300, particle.position)
        }
        sprites { sort = none material = (particle.share, 0, 0, 0) }
    }
}
)");
    const float half = PI / 12;
    stage.player.play("pond", {.place = {.position = {40, 5, -7}, .rotation = {0, std::sin(half), 0, std::cos(half)}}});
    Show show;
    for (u32 tick = 0; tick < 3; ++tick)
    {
        stage.run(1 / 60.f);
        show.make(stage.player, {});
        const auto drawn = show.drawn(Shown::Sprites);
        const auto records = show.records(Shown::Sprites);
        CHECK(drawn.size() == 2 && drawn[0].count == 512 && drawn[1].count == 300, "%zu", drawn.size());
        double mass = 0, along = 0, down = 0, seen = 0, most = 0, wrong = 0;
        for (const Record& record : records.subspan(drawn[0].first, drawn[0].count))
        {
            mass += record.half(12, 0);
            along += record.half(12, 1);
            down += record.half(13, 0);
            seen += record.half(13, 1);
            most = std::max(most, double(record.half(12, 0)));
        }
        for (const Record& record : records.subspan(drawn[1].first, drawn[1].count))
            wrong = std::max(wrong, double(std::abs(record.half(12, 0))));
        CHECK(std::abs(mass - 75) < 0.05 && std::abs(along - 8) < 0.05 && std::abs(down + 16) < 0.05, "%f %f %f", mass, along, down);
        CHECK(seen == 512 * 1.5 && most < 3, "%f %f", seen, most);
        CHECK(wrong < 1e-3, "%f", wrong);
    }

    // What cannot be is told and not left out.
    const auto is_wrong = [](const std::string& text) {
        std::vector<Problem> problems;
        return !compiled(std::string(uses) + text, problems) && !problems.empty();
    };
    const std::string cells = "effect it { grid air { cells = (8, 8, 8) extent = (1, 1, 1) cell.spawn { cell.heat = 1 } ";
    const std::string sparks = "emitter sparks { emitter.update { spawn_burst(count = 1) } particle.spawn { ";
    CHECK(!is_wrong(cells + "cell.update { cell.heat *= 0.5 } } }"));
    CHECK(is_wrong(cells + "cell.update { cell.heat = beside(cold, 1) } } }"));
    CHECK(is_wrong(cells + "cell.update { kill() } } }"));
    CHECK(is_wrong(cells + "particle.update { particle.heat = 1 } } }"));
    CHECK(is_wrong(cells + "} " + sparks + "particle.heat = sample(water.heat, particle.position) } } }"));
    CHECK(is_wrong(cells + "target = card } " + sparks + "particle.heat = sample(air.heat, particle.position) } } }"));
    CHECK(is_wrong(cells + "} " + sparks + "particle.heat = beside(air.heat, 1) } } }"));
    CHECK(is_wrong("effect it { grid air { cells = (8, 8, 8) cell.spawn { cell.heat = 1 } } }"));
    CHECK(is_wrong("effect it { grid air { cells = (512, 512, 512) extent = (1, 1, 1) cell.spawn { cell.heat = 1 } } }"));
}

TEST(effects, particles_see_one_another)
{
    Stage_of stage(std::string(uses) + R"(
effect pair {
    emitter e {
        ages = false motion = none
        emitter.update { spawn(count = emitter.age <= engine.dt * 1.5 ? int(3) : int(0)) }
        particle.spawn { particle.position = (particle.id == 2 ? 100 : float(particle.id), 0, 0) particle.velocity = (0, 0, 0) particle.met = 0 }
        particle.update { particle.met = 0 }
        stage near (pairs = 5) { particle.met += 1 particle.position += (other.position - particle.position) * 0.25 }
        sprites { by = show_met }
    }
}
module show_met { code { record.position = (particle.position.x, particle.met, 0) record.along = (1, 0, 0) record.across = (0, 1, 0) record.color = (1, 1, 1, 1) } }
)");
    stage.player.play("pair", {});
    stage.run(1 / 60.f);
    Show show;
    show.make(stage.player, {});
    const auto records = show.records(Shown::Sprites).first(3);
    std::vector<std::pair<float, float>> found;
    for (const Record& record : records)
        found.emplace_back(std::bit_cast<float>(record.cells[0]), std::bit_cast<float>(record.cells[1]));
    std::ranges::sort(found);
    // The two that are near come half as near; each sees the other where it was before the stage.
    CHECK_NEAR(found[1].first - found[0].first, found[1].second == 1 ? 0.5 : -1, 1e-4);
    CHECK_NEAR(found[2].first, 100, 0);
    CHECK_NEAR(found[2].second, 0, 0);
}

TEST(effects, particles_find_others_by_their_numbers)
{
    Stage_of stage(std::string(uses) + R"(
effect tied {
    emitter posts {
        ages = false motion = none
        emitter.update { spawn(count = emitter.age <= engine.dt * 1.5 ? int(3) : int(0)) }
        particle.spawn { particle.position = (float(particle.id) * 10, 0, 0) particle.velocity = (0, 0, 0) }
    }
    emitter e {
        ages = false motion = none
        emitter.update { spawn(count = emitter.age <= engine.dt * 1.5 ? int(4) : int(0)) }
        particle.spawn {
            particle.position = (float(particle.id), 0, 0) particle.velocity = (0, 0, 0)
            particle.before = spawn.id - 1
            particle.post = 2 - spawn.id
            particle.heard = 0 particle.near = 0 particle.reached = 0
        }
        particle.update { particle.heard = 0 particle.near = 0 }
        stage pull (link = before, repeat = 2) { particle.heard += other.position.x particle.position.x += 0.5 }
        stage look (link = post, of = posts) { particle.reached = other.position.x + 1 }
        stage close (pairs = 2.75, of = posts) { particle.near += 1 }
        sprites { by = show_heard }
    }
}
module show_heard { code { record.position = (particle.position.x, particle.heard, particle.reached) record.along = (1, 0, 0) record.across = (0, 1, 0) record.color = (particle.near, 1, 1, 1) } }
)");
    stage.player.play("tied", {});
    stage.run(1 / 60.f);
    Show show;
    show.make(stage.player, {});
    std::vector<std::array<float, 4>> found;
    for (const Record& record : show.records(Shown::Sprites).first(4))
        found.push_back({std::bit_cast<float>(record.cells[0]), std::bit_cast<float>(record.cells[1]), std::bit_cast<float>(record.cells[2]),
            half_of(record.cells[4] & 0xffff)});
    std::ranges::sort(found);
    // The first has nobody before it; the others hear where theirs was at the beginning of each of the two passes, before
    // it has moved itself in the first and after it in the second.
    const std::array<std::array<float, 4>, 4> right{{{0, 0, 21, 1}, {2, 0, 11, 1}, {3, 2.5, 1, 0}, {4, 4.5, 0, 0}}};
    CHECK(found.size() == right.size());
    for (size_t i = 0; i < std::min(found.size(), right.size()); ++i)
        for (const u32 which : {0, 1, 2})
            CHECK(std::abs(found[i][which] - right[i][which]) < 1e-4f, "%zu: %g, %g, %g", i, found[i][0], found[i][1], found[i][2]);
    CHECK(found[0][3] == right[0][3] && found[3][3] == right[3][3], "%g and %g", found[0][3], found[3][3]);
}

TEST(effects, a_bank_knows_every_effect)
{
    std::map<std::string, std::string, std::less<>> files{
        {"fire/torch.effect", std::string(uses) + R"(
effect smoke { emitter puffs { emitter.update { life_cycle(loops = once, duration = 0.1) spawn_burst(count = 1) } particle.spawn { particle.lifetime = 0.2 } sprites { } } }
effect torch {
    emitter flame {
        ages = false motion = none
        emitter.update { spawn(count = emitter.age <= engine.dt * 1.5 ? int(1) : int(0)) }
        particle.spawn { particle.smoke = play("smoke", repeats = true) particle.left = 1 }
        particle.update { particle.left -= engine.dt if particle.left <= 0 { end(particle.smoke) kill() } }
        sprites { }
    }
}
)"},
        {"broken.effect", "effect broken { emitter e { particle.spawn { particle.x = nonsense(1) } } }"}};
    std::mutex lock;
    std::vector<std::string> said;
    Bank bank([&](const std::string_view name) -> std::optional<std::string> {
        const auto found = files.find(name);
        return found == files.end() ? library_file(name) : std::optional(found->second);
    }, {}, [&](const std::string& line) { const std::scoped_lock held(lock); said.push_back(line); });

    CHECK(bank.prepare("fire\\Torch") != Making::Absent);
    const auto torch = bank.find("fire\\Torch");
    CHECK(torch && torch->children.size() == 1 && torch->children[0].name == "fire/torch/smoke");
    CHECK(bank.prepare("fire\\Torch") == Making::Ready);
    CHECK(!bank.find("fire/water") && said.size() == 1, "%zu", said.size());
    CHECK(!bank.find("broken") && said.size() == 2, "%zu", said.size());
    CHECK(bank.is_endless("fire\\Torch") && bank.find("fire/torch/smoke"));

    EmptyWorld world;
    Player player{[&](const std::string_view name) { return bank.find(name); }, &world};
    player.play(torch, {});
    // The smoke is over in 0.3 seconds and begins anew for as long as the flame burns.
    const auto run = [&](const float seconds) {
        for (float at = 0; at < seconds; at += 1 / 60.f)
            player.tick({.dt = 1 / 60.f});
    };
    run(0.9f);
    CHECK(player.count().instances == 2, "%u", player.count().instances);
    run(0.6f);
    CHECK(player.count().instances == 1, "%u", player.count().instances);

    files["fire/torch.effect"] = std::string(uses) + "effect torch { emitter flame { sprites { } } }";
    const auto changed = bank.reread();
    CHECK(changed.size() == 1 && changed[0].first == torch, "%zu: %s", changed.size(), said.back().c_str());
    CHECK(bank.find("fire\\Torch")->children.empty());
}

// A surface in cells is near the triangle it is of, and no way along an axis leads through it.
TEST(effects, triangles_become_cells)
{
    constexpr std::array<u32, 3> cells{40, 24, 36};
    constexpr u32 words = 2;
    std::mt19937 chance(7);
    const auto random = [&](const float least, const float most) { return std::uniform_real_distribution(least, most)(chance); };
    u32 far_ones = 0, holes = 0, crossed = 0;
    for (u32 time = 0; time < 400; ++time)
    {
        std::vector<u32> bits(words * cells[1] * cells[2]);
        const auto is_in = [&](const std::array<s32, 3>& at) {
            for (u32 i = 0; i < 3; ++i)
                if (at[i] < 0 || at[i] >= s32(cells[i]))
                    return false;
            return (bits[(at[2] * cells[1] + at[1]) * words + at[0] / 32] >> at[0] % 32 & 1) != 0;
        };
        std::array<Fvector, 3> corners;
        const float size = time % 4 ? 12.f : 60.f;
        const Fvector middle{random(0, 40), random(0, 24), random(0, 36)};
        for (Fvector& corner : corners)
            corner.set(middle.x + random(-size, size), middle.y + random(-size, size), middle.z + random(-size, size));
        effects::Solid(cells, bits).add(corners);
        const Fvector normal = Fvector().crossproduct(Fvector().sub(corners[1], corners[0]), Fvector().sub(corners[2], corners[0])).normalize();
        for (s32 z = 0; z < s32(cells[2]); ++z)
            for (s32 y = 0; y < s32(cells[1]); ++y)
                for (s32 x = 0; x < s32(cells[0]); ++x)
                    if (is_in({x, y, z}))
                        far_ones += std::abs(normal.dotproduct(Fvector{float(x) + 0.5f, float(y) + 0.5f, float(z) + 0.5f}.sub(corners[0]))) > 1.75f;
        for (u32 i = 0; i < 200; ++i)
        {
            float a = random(0, 1), b = random(0, 1);
            if (a + b > 1)
                a = 1 - a, b = 1 - b;
            Fvector at = corners[0];
            at.mad(Fvector().sub(corners[1], corners[0]), a).mad(Fvector().sub(corners[2], corners[0]), b);
            const std::array<s32, 3> cell{s32(std::floor(at.x)), s32(std::floor(at.y)), s32(std::floor(at.z))};
            if (std::ranges::any_of(std::array{0, 1, 2}, [&](const s32 axis) { return cell[axis] < 1 || cell[axis] >= s32(cells[axis]) - 1; }))
                continue;
            u32 deep = 0;
            for (const u32 axis : {1u, 2u})
                if (std::abs(normal[axis]) > std::abs(normal[deep]))
                    deep = axis;
            ++crossed;
            bool stops = false;
            for (s32 step = -1; step <= 1; ++step)
            {
                std::array<s32, 3> near_one = cell;
                near_one[deep] += step;
                stops |= is_in(near_one);
            }
            holes += !stops;
        }
    }
    CHECK(crossed > 10000 && !far_ones && !holes, "%u of %u ways go through, %u cells are far", holes, crossed, far_ones);
}

TEST(effects, a_child_is_given_its_own_numbers)
{
    Stage_of stage(R"(
use "library/life.effect"
effect parent {
    emitter e {
        emitter.update { spawn(count = int(system.age < 0.02 ? 2 : 0)) }
        particle.spawn {
            let n = float(spawn.index)
            particle.position = (n * 10, 0, 0)
            play("child", position = particle.position, user.height = n + 3, user.lived = n * 2)
            particle.lifetime = 0.1
        }
        particle.update { particle.age += engine.dt  if particle.age > particle.lifetime { kill() } }
    }
}
effect child {
    user.height = 1
    user.lived = 0
    warm = user.lived
    emitter e {
        ages = false
        emitter.update { spawn(count = int(emitter.age < engine.dt * 1.5 ? 1 : 0)) }
        particle.spawn { particle.born = system.age }
        sprites { position = (engine.position.x, user.height, system.age) }
    }
}
)");
    stage.player.play("parent", {});
    stage.run(0.1f);
    Show show;
    show.make(stage.player, {});
    std::vector<Fvector> seen;
    for (const Drawn& drawn : show.drawn(Shown::Sprites))
        for (const Record& record : show.records(Shown::Sprites).subspan(drawn.first, drawn.count))
            seen.push_back(record.place());
    std::ranges::sort(seen, {}, &Fvector::x);
    CHECK(seen.size() == 2, "%zu", seen.size());
    if (seen.size() == 2)
    {
        CHECK(seen[0].y == 3 && seen[1].y == 4, "%f %f", seen[0].y, seen[1].y);
        CHECK(seen[0].z < 0.2f && seen[1].z > 1.9f && seen[1].z < 2.2f, "%f %f", seen[0].z, seen[1].z);
    }
}

// A model that moves is told which of the motions of its renderer it does and how many seconds of it have gone.
TEST(effects, a_model_and_its_motion)
{
    Stage_of stage(R"(
use "library/show.effect"
effect herd {
    emitter dogs {
        ages = false motion = none
        emitter.update { spawn(count = int(emitter.age < engine.dt * 1.5 ? 3 : 0)) }
        particle.spawn {
            particle.position = (float(spawn.index), 0, 0)
            particle.mesh = 1
            particle.motion = spawn.index
        }
        particle.update { particle.phase += engine.dt * (particle.position.x + 1) }
        mesh { models = "a, b" motions = "stands, walks, runs" }
    }
}
)");
    stage.player.play("herd", {});
    stage.run(1);
    Show show;
    show.make(stage.player, {});
    const auto drawn = show.drawn(Shown::Mesh);
    CHECK(drawn.size() == 1 && drawn[0].count == 3, "%zu", drawn.size());
    if (drawn.size() != 1 || drawn[0].count != 3)
        return;
    for (const Record& record : show.records(Shown::Mesh).subspan(drawn[0].first, 3))
    {
        const float which = record.place().x;
        CHECK(record.half(13, 1) == which && record.cells[14] == 1, "%f of %f, the model %u", record.half(13, 1), which, record.cells[14]);
        CHECK_NEAR(record.number(15), which + 1, 0.05f, "how far it is");
    }
}

// What the particles of an effect carry comes out of a save with it, under tickets that are nobody else's.
TEST(effects, what_is_carried_comes_back)
{
    Stage_of stage(std::string(uses) + R"(
effect trail {
    emitter puffs {
        emitter.update { spawn_rate(per_second = 60) }
        particle.spawn { particle.lifetime = 0.2 }
    }
}
effect rocket {
    emitter body {
        emitter.update { spawn_burst(count = 2) }
        particle.spawn {
            particle.lifetime = 100
            particle.position = (10 * float(spawn.index), 0, 0)
            particle.velocity = (0, 0, 1)
            particle.trail = play("trail", repeats = true)
            particle.hum = sound("hum", repeats = true)
        }
        particle.update { carry(particle.trail) carry(particle.hum, volume = 0.5) }
    }
}
)");
    const Handle first = stage.player.play("rocket", {});
    stage.run(1);
    const std::vector<u8> bytes = stage.player.keep(first);
    // Of two made from one save each carries its own, and the first goes on with what it has.
    const Handle second = stage.player.restore(bytes), third = stage.player.restore(bytes);
    CHECK(stage.player.is_playing(second) && stage.player.is_playing(third));
    std::set<u32> begun;
    std::map<u32, float> farthest;
    for (u32 tick = 0; tick < 30; ++tick)
    {
        stage.run(1 / 60.f);
        for (const Sounding& it : stage.player.sounds())
        {
            if (it.deed == Played::Deed::Begins)
                CHECK(begun.insert(it.ticket).second && it.name == "hum" && it.repeats && (it.whose == second || it.whose == third));
            farthest[it.ticket] = it.position.z;
        }
    }
    CHECK(begun.size() == 4 && farthest.size() == 6, "%zu begun, %zu heard", begun.size(), farthest.size());
    for (const auto& [ticket, z] : farthest)
        CHECK_NEAR(z, 1.5f, 0.05f, "where a sound is");
    CHECK(stage.player.count().instances == 9, "%u play", stage.player.count().instances);
    stage.player.remove(second);
    stage.player.remove(third);
    stage.run(0.5f);
    CHECK(stage.player.count().instances == 3, "%u play", stage.player.count().instances);

    for (size_t length = 0; length < bytes.size(); length += 5)
        CHECK(!stage.player.is_playing(stage.player.restore(std::span(bytes).first(length))), "%zu bytes", length);
    stage.run(0.5f);
    CHECK(stage.player.count().instances == 3, "%u play after broken saves", stage.player.count().instances);
}

// What is misspelt is told, and where: in its own file.
TEST(effects, misspelt_settings_are_told)
{
    const auto told = [](const std::string& text) {
        std::vector<Problem> problems;
        (void)compiled(text, problems);
        std::string all;
        for (const Problem& problem : problems)
            all += to_text(problem) + "\n";
        return all;
    };
    const auto of = [](const std::string& effect, const std::string& emitter, const std::string& renderer) {
        return std::string(uses) + "effect x {\n" + effect + "\nemitter e {\n" + emitter +
            "\nemitter.update { spawn_rate(per_second = 5) }\n" + renderer + "\n}\n}\n";
    };
    CHECK(told(of("culled = sleep yields = oldest", "target = processor space = local", "sprites { sort = none cull = back }")).empty());
    CHECK(told(of("culled = sleeps", "", "")).contains("'culled' is one of: stop, remove, sleep"));
    CHECK(told(of("", "target = gpu", "")).contains("'target' is one of: processor, card"));
    CHECK(told(of("", "", "sprites { sorted = none }")).contains("a sprites has no 'sorted'"));
    CHECK(told(of("", "", "ribbon { models = \"a\" }")).contains("a ribbon has no 'models'"));
    CHECK(told(of("", "", "ribbon { shape = round }")).contains("'shape' is one of: plane, cross, tube"));
    CHECK(told(std::string(uses) + "effect x { emitter e { emitter.update { spawn_rate(per_second = 5) } particle.update { if true { let a = 1 } particle.rotation = a } } }")
              .contains("'a'"));

    // A model of another file that is wrong is told under that file's name.
    const std::string model = "effect models {\n emitter smoke {\n  most = 10\n  space = here\n }\n}\n";
    std::vector<Problem> problems;
    Shelf own([&](const std::string_view name) -> std::optional<std::string> { return name == "own/models.effect" ? std::optional(model) : library_file(name); });
    Library library(own.standard(problems), own.reader());
    library.add(own.take("own/models.effect", problems));
    const auto source = std::make_shared<const SourceFile>(parse("test.effect", "effect x {\n emitter e like own/models.effect/smoke { }\n}\n", problems));
    library.add(source);
    (void)compile(source->effects.front(), "test.effect", library, problems);
    CHECK(problems.size() == 1 && problems[0].file == "own/models.effect" && problems[0].place.line == 4, "%s",
        problems.empty() ? "nothing is told" : to_text(problems[0]).c_str());
}
