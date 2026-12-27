// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What effects are made of: the action lists of particles.xr and of a module's old effects, and the texts of new ones.
// They are read, made and played for a second.
#include "../fuzz.h"

#include "xrCore/FMesh.hpp"
#include "xrEffects/Compile/Samples.h"
#include "xrEffects/Play/Bank.h"
#include "xrEffects/Play/Player.h"
#include "xrEffects/Play/Show.h"

#include <bit>
#include <fstream>
#include <iterator>

namespace
{
std::optional<std::string> library(const std::string_view file)
{
    std::ifstream in(std::string(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/effects/").append(file), std::ios::binary);
    if (!in)
        return {};
    return std::string(std::istreambuf_iterator<char>(in), {});
}

struct Surroundings final : effects::World
{
    void cast(const effects::Question& question) const override
    {
        for (u32 lane = 0; lane < question.lanes; ++lane)
        {
            const float from = question.arguments[1][lane], to = question.arguments[4][lane];
            const bool hits = question.asked[lane] && from > 0 && to < 0;
            const float values[9]{std::bit_cast<float>(hits ? ~0u : 0u), hits ? from / (from - to) : 1.f, question.arguments[3][lane], hits ? 0.f : to,
                question.arguments[5][lane], 0, 1, 0, 0};
            for (u32 i = 0; i < 9; ++i)
                if (question.answers[i])
                    question.answers[i][lane] = values[i];
        }
    }
    float exposure(const Fvector&) const override { return 0.5f; }
    void feel_wind(const effects::Question& question) const override { fill(question, 3, 1.5f); }
    void feel_stir(const effects::Question& question) const override { fill(question, 3, 0.5f); }
    void find_solid(const Fmatrix&, const std::array<u32, 3>& cells, const std::span<u32> bits) const override
    {
        if (cells[0] && !bits.empty())
            bits[0] = 1;
    }
    void ask_stirred(const effects::Question& question) const override { fill(question, 1, std::bit_cast<float>(~0u)); }

private:
    static void fill(const effects::Question& question, const u32 count, const float value)
    {
        for (u32 i = 0; i < count; ++i)
            if (question.answers[i])
                std::fill_n(question.answers[i], question.lanes, value);
    }
};

void play(effects::Bank& bank, const std::string_view name)
{
    const auto effect = bank.find(name);
    if (!effect)
        return;
    const Surroundings world;
    effects::Player player([&](const std::string_view other) { return bank.find(other); }, &world);
    effects::Show show;
    const effects::Handle handle = player.play(effect, {.place = {.position = {0, 0.2f, 0}}});
    effects::Moment moment;
    moment.dt = 1.f / 30.f;
    for (int step = 0; step < 30; ++step)
    {
        if (step == 25)
            player.stop(handle);
        player.tick(moment);
        show.make(player, moment.viewer);
    }
}
} // namespace

FUZZ(particle_actions)
{
    if (bytes.size() < 4)
        return;
    using effects::classic::Sprite;
    Sprite sprite;
    sprite.name = "sprite";
    sprite.shader = sprite.texture = "nothing";
    sprite.most = bytes[0];
    sprite.flags = Sprite::drawn | (bytes[1] & 1 ? Sprite::collides | Sprite::ends_at_walls : 0) |
        (bytes[1] & 2 ? Sprite::framed | Sprite::animated : 0) | (bytes[1] & 4 ? Sprite::random_frame | Sprite::random_way : 0);
    sprite.frame_count = s8(bytes[2]);
    sprite.frame_speed = float(s8(bytes[3]));
    const auto actions = std::as_bytes(bytes.subspan(4));
    sprite.actions.assign(actions.begin(), actions.end());
    effects::classic::Definitions old;
    old.add(std::move(sprite));
    effects::Bank bank(&library, std::move(old), [](const std::string&) {});
    play(bank, "sprite");
}
SEEDS(particle_actions)
{
    constexpr u32 kinds = 32;
    for (u32 kind = 0; kind < kinds; ++kind)
    {
        CMemoryWriter file;
        file.w_u32(0x0a030732);
        file.w_u32(1);
        for (const u32 word : {kind, 0u, kind})
            file.w_u32(word);
        for (int number = 0; number < 80; ++number)
            file.w_u32(number % 17 ? std::bit_cast<u32>(1.f) : 0);
        seeds.add(file);
    }
}

FUZZ(effect_text)
{
    const std::string text = fuzz::text(bytes);
    const auto read = [&](const std::string_view file) -> std::optional<std::string> { return file == "effect.effect" ? text : library(file); };
    effects::Bank bank(read, {}, [](const std::string&) {});
    play(bank, "effect");
}
SEEDS(effect_text)
{
    seeds.add(R"(use "library/motion.effect"
use "library/life.effect"
use "library/show.effect"
effect effect {
    user.rate = 20
    emitter sparks {
        most = 64
        emitter.update { life_cycle(loops = once, duration = 1) spawn_rate(per_second = user.rate) }
        particle.spawn { particle.lifetime = 1  particle.velocity = (0, 5, 0) }
        particle.update { gravity() }
        sprites { }
    }
})");
}

// A surface to be born on: a model's file, which a module may bring.
FUZZ(effect_surface)
{
    std::string why;
    (void)effects::read_surface(fuzz::text(bytes), why);
}
SEEDS(effect_surface)
{
    CMemoryWriter file;
    file.open_chunk(OGF_VERTICES);
    file.w_u32(0x112);
    file.w_u32(3);
    for (const float number : {-1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f})
        file.w_float(number);
    file.close_chunk();
    file.open_chunk(OGF_INDICES);
    file.w_u32(3);
    for (const u16 index : {0, 1, 2})
        file.w_u16(index);
    file.close_chunk();
    seeds.add(file);
}

namespace
{
constexpr const char* kept_effect = R"(use "library/show.effect"
use "library/motion.effect"
effect effect {
    user.rate = 20
    emitter stays {
        ages = false
        emitter.update { spawn(count = int(emitter.age < engine.dt * 1.5 ? 70 : 0)) }
        particle.spawn { particle.velocity = (random(-1, 1), 0, 1) particle.mood = 3 }
        particle.update { particle.mood += engine.dt }
        sprites { size = (particle.mood, 1) }
    }
    grid heat { cells = (8, 8, 8) extent = (1, 1, 1) target = processor cell.spawn { cell.warm = 0 } cell.update { cell.warm += engine.dt } volume { density = cell.warm } }
})";
}

// An effect out of a save.
FUZZ(effect_save)
{
    const auto read = [&](const std::string_view file) -> std::optional<std::string> { return file == "effect.effect" ? std::string(kept_effect) : library(file); };
    static effects::Bank bank(read, {}, [](const std::string&) {});
    const Surroundings world;
    effects::Player player([&](const std::string_view other) { return bank.find(other); }, &world);
    if (!player.is_playing(player.restore(std::span(bytes.data(), bytes.size()))))
        return;
    effects::Moment moment;
    moment.dt = 1.f / 30.f;
    effects::Show show;
    for (int step = 0; step < 4; ++step)
    {
        player.tick(moment);
        show.make(player, moment.viewer);
    }
}
SEEDS(effect_save)
{
    const auto read = [&](const std::string_view file) -> std::optional<std::string> { return file == "effect.effect" ? std::string(kept_effect) : library(file); };
    effects::Bank bank(read, {}, [](const std::string& problem) { R_ASSERT2(false, problem.c_str()); });
    const Surroundings world;
    effects::Player player([&](const std::string_view other) { return bank.find(other); }, &world);
    const effects::Handle handle = player.play(bank.find("effect"), {});
    effects::Moment moment;
    moment.dt = 1.f / 30.f;
    for (int step = 0; step < 10; ++step)
        player.tick(moment);
    CMemoryWriter file;
    const std::vector<u8> bytes = player.keep(handle);
    file.w(bytes.data(), bytes.size());
    seeds.add(file);
}
