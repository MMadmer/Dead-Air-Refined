// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Effects of a text on a stage of their own: a world with a floor and nothing else in it.
#pragma once

#include "check.h"

#include "xrCore/xrCore.h"
#include "xrCore/FMesh.hpp"
#include "xrEffects/Compile/Compiler.h"
#include "xrEffects/Play/Player.h"
#include "xrEffects/Play/Show.h"

#include <bit>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>

namespace tests::of_effects
{
using namespace effects;

// A square of two triangles, 2 metres wide, as a model's file.
inline std::string square_model()
{
    CMemoryWriter file;
    file.open_chunk(OGF_VERTICES);
    file.w_u32(0x112);
    file.w_u32(4);
    for (const Fvector2 corner : {Fvector2{-1, -1}, Fvector2{1, -1}, Fvector2{1, 1}, Fvector2{-1, 1}})
        for (const float number : {corner.x, 0.f, corner.y, 0.f, 1.f, 0.f, 0.f, 0.f})
            file.w_float(number);
    file.close_chunk();
    file.open_chunk(OGF_INDICES);
    file.w_u32(6);
    for (const u16 index : {0, 1, 2, 0, 2, 3})
        file.w_u16(index);
    file.close_chunk();
    return {reinterpret_cast<const char*>(file.pointer()), file.size()};
}

inline std::optional<std::string> library_file(const std::string_view name)
{
    std::ifstream file(std::string(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/effects/") + std::string(name), std::ios::binary);
    if (!file)
        return name == "square.ogf" ? std::optional(square_model()) : std::nullopt;
    return std::string(std::istreambuf_iterator<char>(file), {});
}

inline void tell(const std::vector<Problem>& problems)
{
    for (const Problem& problem : problems)
        CHECK(problem.warning, "%s", to_text(problem).c_str());
}

struct EmptyWorld final : World
{
    // A floor at the height of nothing.
    void cast(const Question& question) const override
    {
        for (u32 i = 0; i < question.lanes; ++i)
        {
            const float from = question.arguments[1][i], to = question.arguments[4][i];
            const bool hit = from >= 0 && to < 0;
            const float share = hit ? from / (from - to) : 1;
            const auto answer = [&](const u32 which, const float value) {
                if (question.answers[which])
                    question.answers[which][i] = value;
            };
            answer(0, std::bit_cast<float>(hit ? ~0u : 0u));
            answer(1, share);
            for (u32 axis = 0; axis < 3; ++axis)
            {
                const float a = question.arguments[axis][i], b = question.arguments[axis + 3][i];
                answer(2 + axis, a + (b - a) * share);
                answer(5 + axis, axis == 1 ? 1.f : 0.f);
            }
            answer(8, 0);
        }
    }
    void find_solid(const Fmatrix& place, const std::array<u32, 3>& cells, const std::span<u32> bits) const override
    {
        const u32 words = (cells[0] + 31) / 32;
        for (u32 x = 0; x < cells[0]; ++x)
            for (u32 y = 0; y < cells[1]; ++y)
                for (u32 z = 0; z < cells[2]; ++z)
                    if (Fvector low, high; place.transform_tiny(low, Fvector().set(float(x), float(y), float(z))),
                        place.transform_tiny(high, Fvector().set(float(x), float(y + 1), float(z))), low.y <= 0 && high.y > 0)
                        bits[(size_t(z) * cells[1] + y) * words + x / 32] |= 1u << x % 32;
    }
    void feel_stir(const Question& question) const override { feel_wind(question); }
    void ask_stirred(const Question& question) const override
    {
        if (question.answers[0])
            std::fill_n(question.answers[0], question.lanes, 0.f);
    }
    float exposure(const Fvector&) const override { return 1; }
    void feel_wind(const Question& question) const override
    {
        for (u32 axis = 0; axis < 3; ++axis)
            if (question.answers[axis])
                std::fill_n(question.answers[axis], question.lanes, axis == 0 ? 1.f : 0.f);
    }
    // A shower to one side.
    void feel_rain(const Question& question) const override
    {
        if (question.answers[0])
            std::transform(question.arguments[0], question.arguments[0] + question.lanes, question.answers[0],
                [](const float x) { return x > 0 ? 0.5f : 0.f; });
    }
};

// Effects of a text, by their names.
struct Stage_of
{
    std::map<std::string, std::shared_ptr<const Effect>, std::less<>> effects;
    EmptyWorld world;
    Player player;

    // `data` are the other files the text names, `other` is a world to play in place of the empty one.
    explicit Stage_of(const std::string_view text, const std::map<std::string, std::string, std::less<>>& data = {}, const World* const other = nullptr)
        : player(
              [this](const std::string_view name) {
                  const auto found = effects.find(name);
                  return found == effects.end() ? nullptr : found->second;
              },
              other ? other : &world)
    {
        std::vector<Problem> problems;
        Shelf shelf([&](const std::string_view name) -> std::optional<std::string> {
            const auto known = data.find(name);
            return name == "test.effect" ? std::optional(std::string(text)) : known != data.end() ? std::optional(known->second) : library_file(name);
        });
        Library library(shelf.standard(problems), shelf.reader());
        gather(library, "test.effect", shelf, problems);
        for (const Block& effect : library.files().back()->effects)
            effects[effect.name] = compile(effect, "test.effect", library, problems);
        tell(problems);
    }
    void run(const float seconds, const float dt = 1.f / 60.f)
    {
        for (float at = 0; at + dt * 0.5f < seconds; at += dt)
            player.tick({.dt = dt});
    }
};
inline Shelf& shelf()
{
    static Shelf made([](const std::string_view name) { return library_file(name); });
    return made;
}

// An effect with the whole library at its hand; nothing when it is wrong.
inline std::shared_ptr<const Effect> compiled(const std::string& text, std::vector<Problem>& problems)
{
    Library library(shelf().standard(problems), shelf().reader());
    const auto source = std::make_shared<const SourceFile>(parse("test.effect", text, problems));
    library.add(source);
    if (std::ranges::any_of(problems, [](const Problem& problem) { return !problem.warning; }))
        return nullptr;
    return compile(source->effects.front(), "test.effect", library, problems);
}

constexpr std::string_view uses = "use \"library/motion.effect\"\nuse \"library/life.effect\"\nuse \"library/show.effect\"\n";

inline float half_of(const u32 bits)
{
    const u32 exponent = bits >> 10 & 31, mantissa = bits & 1023;
    const float size = exponent ? std::ldexp(1.f + float(mantissa) / 1024.f, int(exponent) - 15) : std::ldexp(float(mantissa), -24);
    return bits & 0x8000 ? -size : size;
}
inline float cell(const Record& record, const u32 which) { return std::bit_cast<float>(record.cells[which]); }
} // namespace tests::of_effects
