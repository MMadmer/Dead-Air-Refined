// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The effects of particles.xr in the language of effects.
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/xr_ini.h"
#include "xrEffects/Classic/Definitions.h"
#include "xrEffects/Compile/Compiler.h"
#include "xrEffects/Play/Player.h"
#include "xrEffects/Program/Tables.h"
#include "xrEffects/Run/Runner.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <optional>
#include <string>

namespace
{
using namespace effects;

std::optional<std::string> file_of(const std::string& name)
{
    std::ifstream file(name, std::ios::binary);
    if (!file)
        return {};
    return std::string(std::istreambuf_iterator<char>(file), {});
}

std::unique_ptr<Effect> made(const std::string& text, std::vector<Problem>& problems)
{
    Shelf shelf([&](const std::string_view name) -> std::optional<std::string> {
        return name == "classic.effect" ? std::optional(text) :
                                          file_of(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/effects/" + std::string(name));
    });
    Library library(shelf.standard(problems));
    gather(library, "classic.effect", shelf, problems);
    if (std::ranges::any_of(problems, [](const Problem& p) { return !p.warning; }))
        return nullptr;
    return compile(library.files().back()->effects.front(), "classic.effect", library, problems);
}

// How many numbers of a page the machine code makes otherwise than the interpreter.
u32 differs(const Program& program, const u32 slots, const u32 instance_slots, const float* const numbers)
{
    if (program.empty() || program.asks())
        return 0;
    std::vector<float> constants, instance(instance_slots * instance_lanes);
    for (const u32 bits : program.constants)
        constants.push_back(std::bit_cast<float>(bits));
    tests::Random random{u32(program->shape) | 1};
    for (float& number : instance)
        number = random(-4, 4);
    u32 results = slots;
    for (const Program::Write& write : program->writes)
        results = std::max(results, write.slot + 1);
    struct alignas(64) Lines
    {
        float numbers[16];
    };
    const auto page = [&] { return std::vector<Lines>(results * page_lanes / 16); };
    auto of_one = page(), of_other = page(), made_by_one = page(), made_by_other = page();
    float* const one = of_one[0].numbers;
    float* const other = of_other[0].numbers;
    float* const one_result = made_by_one[0].numbers;
    float* const other_result = made_by_other[0].numbers;
    for (u32 i = 0; i < results * page_lanes; ++i)
        one[i] = other[i] = random(-4, 4);
    const auto run = [&](const bool native, float* const attributes, float* const made) {
        return Runner(program, page_lanes, native).run({.attributes = attributes, .instance = instance.data(), .constants = constants.data(),
            .tables = numbers, .results = made, .lanes = page_lanes});
    };
    u32 wrong = run(false, one, one_result) != run(true, other, other_result);
    const auto count = [&](const float* const a, const float* const b) {
        for (u32 i = 0; i < results * page_lanes; ++i)
            wrong += std::bit_cast<u32>(a[i]) != std::bit_cast<u32>(b[i]) && !(std::isnan(a[i]) && std::isnan(b[i]));
    };
    count(one, other), count(one_result, other_result);
    return wrong;
}
} // namespace

// All that a game's particles.xr holds.
TEST(effects, every_definition_of_a_game)
{
    if (!tests::mount_game())
        return;
    IReader* const file = FS.r_open("$game_data$", "particles.xr");
    CHECK(file, "the game has no particles.xr");
    if (!file)
        return;
    classic::Definitions all;
    CHECK(all.load(*file));
    FS.r_close(const_cast<IReader*&>(file));
    // The rules of these sources, not of the game that is mounted.
    const std::string configs = GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/";
    const auto rules = [&](const char* const name) {
        std::string text = file_of(configs + name).value_or("");
        IReader reader(text.data(), text.size());
        return CInifile(&reader);
    };
    all.resolve_wind(rules("dead_air_x64_wind.ltx"));
    all.resolve_fluids(rules("dead_air_x64_fire.ltx"));
    all.check_groups();

    const std::vector<std::string> names = all.names();
    std::map<std::string, u32> wrong;
    Lock lock;
    std::atomic<u64> spent = 0, texts = 0;
    std::atomic<u32> longest = 0, programs = 0;
    std::vector<std::shared_ptr<const Effect>> kept;
    const auto for_programs = [](const Effect& effect, const auto& see) {
        see(effect.start);
        see(effect.update);
        for (const Emitter& emitter : effect.emitters)
        {
            see(emitter.spawn);
            see(emitter.update);
            for (const Handler& handler : emitter.handlers)
                see(handler.spawn);
            for (const Renderer& renderer : emitter.renderers)
                see(renderer.program);
        }
    };
    const auto begun = std::chrono::steady_clock::now();
#ifdef __SANITIZE_ADDRESS__
    constexpr u32 every = 40; // all of them take nine minutes there
#else
    constexpr u32 every = 1;
#endif
    xr_parallel_for("effects", TaskRange<u32>(0, u32(names.size()) / every, 1), [&](const TaskRange<u32>& range) {
        for (u32 i = range.begin() * every; i < range.end() * every; i += every)
            for (const bool local : {false, true})
            {
                std::string why;
                const std::string text = classic::written(all, names[i], local, why);
                std::vector<Problem> problems;
                const auto from = std::chrono::steady_clock::now();
                const std::shared_ptr<const Effect> effect = made(text, problems);
                const u32 took = u32(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
                spent += took;
                texts += text.size();
                for (u32 most = longest; took > most && !longest.compare_exchange_weak(most, took);)
                    ;
                ScopeLock hold{&lock};
                if (!why.empty())
                    ++wrong[why];
                for (const Problem& problem : problems)
                    if (++wrong[problem.text] == 1)
                        printf("  %s: %s\n", names[i].c_str(), to_text(problem).c_str());
                if (!effect && problems.empty())
                    ++wrong["nothing was made"];
                if (effect && !local)
                    kept.push_back(effect);
                if (!effect || !has_native())
                    continue;
                const auto check = [&](const Program& program, const Emitter& emitter) {
                    programs += !program.empty() && !program.asks();
                    if (differs(program, emitter.particle.slots + emitter.born.slots, effect->instance.slots, tables::begin()))
                        ++wrong["machine code of " + names[i]];
                };
                for (const Emitter& emitter : effect->emitters)
                {
                    check(emitter.spawn, emitter);
                    check(emitter.update, emitter);
                    for (const Renderer& renderer : emitter.renderers)
                        check(renderer.program, emitter);
                }
            }
    });
    const auto took = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
    // The fires of cells are effects of their own, which these play.
    std::set<std::string> fires;
    for (const auto& effect : kept)
        for (const Effect::Child& child : effect->children)
            if (child.name.starts_with("da_fire"))
                fires.insert(child.name);
    CHECK(every > 1 || fires.size() == 8, "%zu", fires.size());
    for (const std::string& name : fires)
    {
        std::string why;
        std::vector<Problem> problems;
        const std::shared_ptr<const Effect> effect = made(classic::written(all, name, false, why), problems);
        for (const Problem& problem : problems)
            ++wrong[std::format("{}: {}", name, to_text(problem))];
        CHECK(effect && effect->emitters.size() == (name.contains("barrel") ? 3 : 4), "%s", name.c_str());
    }
    // What all of them together weigh: programs that differ in numbers alone have one recipe.
    std::set<const Recipe*> recipes;
    size_t shared = 0, alone = 0;
    for (const auto& effect : kept)
        for_programs(*effect, [&](const Program& program) {
            const size_t size = program->steps.size() * sizeof(Step) + (program->arguments.size() + program->numbers.size()) * 4 + program->writes.size() * 8;
            alone += size;
            shared += (recipes.insert(program.recipe.get()).second ? size : 0) + program.constants.size() * 4;
        });
    printf("  %zu effects have %zu recipes of programs, %.1f MB in place of %.1f\n", kept.size(), recipes.size(), double(shared) / 1024 / 1024, double(alone) / 1024 / 1024);
    printf("  %zu effects and %zu groups twice: %.2f s, %.2f ms each, %.1f ms the longest, %.1f MB of text, %u programs\n", all.sprites(), all.groups(), took,
        double(spent) / 1000 / (names.size() * 2), longest / 1000.0, double(texts) / 1024 / 1024, programs.load());
    for (const auto& [what, times] : wrong)
        CHECK(false, "%u times: %s", times, what.c_str());
}

namespace
{
// An action list as a file holds it.
struct Actions
{
    std::vector<u32> words{0};

    Actions& action(const u32 type, const u32 flags = 0)
    {
        ++words[0];
        words.insert(words.end(), {type, flags, type});
        return *this;
    }
    Actions& operator<<(const float number) { return words.push_back(std::bit_cast<u32>(number)), *this; }
    Actions& point(const float x, const float y, const float z)
    {
        words.push_back(0);
        *this << x << y << z;
        words.insert(words.end(), 13, 0);
        return *this;
    }
    // Particles that stand where they are born and live for so many seconds.
    static Actions standing(const float rate, const float life)
    {
        Actions made;
        made.action(10) << life << 0.f;
        made.action(12);
        made.action(21).point(0, 0, 0).point(0, 0, 0).point(0, 0, 0).point(1, 1, 1).point(1, 1, 1) << 1.f << rate << 0.f << 0.f;
        made.words.insert(made.words.end(), 4, 0);
        return made;
    }
    std::string text() const
    {
        std::string made = std::format("[actions]\nsize = {}\n", words.size() * 4);
        const auto* const bytes = reinterpret_cast<const u8*>(words.data());
        for (size_t at = 0, line = 0; at < words.size() * 4; ++line)
        {
            std::format_to(std::back_inserter(made), "data_{:04} = ", line);
            for (size_t i = 0; i < 64 && at < words.size() * 4; ++i, ++at)
                std::format_to(std::back_inserter(made), "{:02x}", bytes[at]);
            made += "\n";
        }
        return made;
    }
};

CInifile ini_of(std::string text)
{
    IReader reader(text.data(), text.size());
    return CInifile(&reader);
}

struct Playing
{
    classic::Definitions all;
    Player player{[this](const std::string_view name) -> std::shared_ptr<const Effect> {
                      std::string why;
                      std::vector<Problem> problems;
                      const std::string text = classic::written(all, name, false, why);
                      if (text.empty())
                          return nullptr;
                      std::shared_ptr<const Effect> effect = made(text, problems);
                      for (const Problem& problem : problems)
                          CHECK(false, "%s", to_text(problem).c_str());
                      return effect;
                  },
        nullptr};

    void sprite(const char* name, const std::string& flags, const Actions& actions, const char* more = "")
    {
        std::string why;
        CHECK(all.load_sprite(name, ini_of("[_effect]\nmax_particles = 100\nflags = " + flags + "\n[sprite]\nshader = s\ntexture = t\n" + more + actions.text()), why), "%s", why.c_str());
    }
    u32 after(const u32 steps)
    {
        for (u32 i = 0; i < steps; ++i)
            player.tick({.dt = 0.033f});
        return player.count().particles;
    }
};
} // namespace

// One group: an item from the beginning, one that begins later and is cleared at its end, one that is off, and a child that
// goes along with every particle.
TEST(effects, a_group_keeps_its_times)
{
    Playing playing;
    playing.sprite("steady", "1", Actions::standing(1 / 0.033f, 0.0989f));
    playing.sprite("late", "1", Actions::standing(1 / 0.033f, 100));
    playing.sprite("child", "16385", Actions::standing(1 / 0.033f, 0.0329f), "[timelimit]\nvalue = 0.01\n");
    std::string why;
    CHECK(playing.all.load_group("group", ini_of(R"([_group]
effects_count = 3
timelimit = 1
[effect_0000]
effect_name = steady
on_play_child = ""
on_birth_child = ""
on_death_child = ""
time0 = 0
time1 = 0
flags = 5
[effect_0001]
effect_name = late
on_play_child = ""
on_birth_child = ""
on_death_child = ""
time0 = 0.32
time1 = 0.5
flags = 4
[effect_0002]
effect_name = late
on_play_child = ""
on_birth_child = ""
on_death_child = ""
time0 = 0
time1 = 0
flags = 0
)"), why));
    playing.all.check_groups();
    const Handle handle = playing.player.play("group", {});
    CHECK(handle);
    // Four of the first are there at once; the second gives one with every step from 0.33 on and all of them go at 0.5.
    const u32 begun = playing.after(9);
    CHECK(begun == 4, "%u", begun);
    const u32 both = playing.after(4);
    CHECK(both == 4 + 4, "%u", both);
    const u32 cleared = playing.after(5);
    CHECK(cleared == 4, "%u", cleared);
    playing.after(16);
    CHECK(!playing.player.is_playing(handle), "the group did not end");
}
