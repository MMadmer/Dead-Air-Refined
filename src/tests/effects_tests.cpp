// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The system of effects: its language, its compiler, and that machine code and the interpreter give the same numbers.
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrEffects/Compile/Compiler.h"
#include "xrEffects/Program/Program.h"
#include "xrEffects/Run/Runner.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <optional>
#include <random>
#include <vector>

namespace
{
using namespace effects;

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
        return runner.run({attributes, instance, constants.data(), tables, nullptr, lanes});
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
        for (u32 i = 0; i < 4; ++i)
            floats.push_back(g.input(i, Kind::Float));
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
        const u32 lanes = 1 + below(page_lanes);
        const u64 lives = one.run(program, false, lanes), lives_too = other.run(program, true, lanes);
        CHECK(lives == lives_too, "round %u", round);
        for (u32 slot = 0; slot < 16; ++slot)
            for (u32 i = 0; i < lanes; ++i)
                CHECK(same_bits(one.attributes[slot * page_lanes + i], other.attributes[slot * page_lanes + i]), "round %u, slot %u, lane %u: %g %g",
                    round, slot, i, one.attributes[slot * page_lanes + i], other.attributes[slot * page_lanes + i]);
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
std::optional<std::string> library_file(const std::string_view name)
{
    std::ifstream file(std::string(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/effects/") + std::string(name), std::ios::binary);
    if (!file)
        return {};
    return std::string(std::istreambuf_iterator<char>(file), {});
}

std::unique_ptr<Effect> made_of(const std::string_view text, std::vector<Problem>& problems)
{
    Library library;
    const Reader reader = [&](const std::string_view name) -> std::optional<std::string> {
        return name == "test.effect" ? std::optional(std::string(text)) : library_file(name);
    };
    gather(library, "test.effect", reader, problems);
    if (std::ranges::any_of(problems, [](const Problem& p) { return !p.warning; }))
        return nullptr;
    return compile(library.files().back()->effects.front(), "test.effect", library, problems);
}

void tell(const std::vector<Problem>& problems)
{
    for (const Problem& problem : problems)
        CHECK(problem.warning, "%s", to_text(problem).c_str());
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
    std::printf("steps: spawn %zu, update %zu, show %zu, instance %zu and %zu\n", smoke.spawn.steps.size(), smoke.update.steps.size(),
        smoke.renderers.front().program.steps.size(), effect->start.steps.size(), effect->update.steps.size());
}
