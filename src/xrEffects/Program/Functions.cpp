// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Functions.h"
#include "World.h"

#include <algorithm>

namespace effects
{
namespace
{
constexpr FunctionValue place[]{{Kind::Float, 3}}, way[]{{Kind::Float, 3}}, ball[]{{Kind::Float, 3}, {Kind::Float, 1}};
constexpr FunctionValue yes_or_no[]{{Kind::Truth, 1}}, ticket[]{{Kind::Int, 1}};

// From one point to another: whether something stands between them, how far on the way, where, how it is turned and what
// it is made of. Things that move are asked only when `objects` says so.
constexpr FunctionValue ray_takes[]{{Kind::Float, 3}, {Kind::Float, 3}, {Kind::Truth, 1}};
constexpr FunctionValue ray_answers[]{{Kind::Truth, 1}, {Kind::Float, 1}, {Kind::Float, 3}, {Kind::Float, 3}, {Kind::Int, 1}};
constexpr std::string_view ray_names[]{"hit", "share", "position", "normal", "material"};

constexpr FunctionValue body_answers[]{{Kind::Float, 3}, {Kind::Float, 3}, {Kind::Float, 3}};
constexpr std::string_view body_names[]{"position", "normal", "velocity"};

void tell_event(const Question& question)
{
    EventRows& rows = question.teller->events[u32(reinterpret_cast<const s32*>(question.arguments[0])[0])];
    const u32 width = question.argument_count - 1;
    rows.width = width;
    for (u32 lane = 0; lane < question.lanes; ++lane)
        if (question.asked[lane])
        {
            for (u32 i = 0; i < width; ++i)
                rows.numbers.push_back(question.arguments[1 + i][lane]);
            ++rows.count;
        }
}

template <Played::Deed deed>
void play_effect(const Question& question)
{
    for (u32 lane = 0; lane < question.lanes; ++lane)
    {
        const bool answers = deed == Played::Deed::Begins && question.answers[0];
        if (answers)
            question.answers[0][lane] = 0;
        const u32 which = std::bit_cast<u32>(question.arguments[0][lane]);
        if (!question.asked[lane] || (deed != Played::Deed::Begins && !which))
            continue;
        Played& played = question.teller->played.emplace_back(Played{deed, which, 0, {}});
        if (answers)
        {
            played.ticket = question.teller->tickets->fetch_add(1, std::memory_order_relaxed);
            question.answers[0][lane] = std::bit_cast<float>(played.ticket);
        }
        if (deed != Played::Deed::Ends)
            for (u32 i = 0; i < std::size(played.numbers); ++i)
                played.numbers[i] = question.arguments[1 + i][lane];
    }
}

void feel_body(const Question& question)
{
    if (question.holder && question.holder->body)
    {
        question.holder->body->feel(question);
        return;
    }
    const Holder nobody{};
    const Holder& holder = question.holder ? *question.holder : nobody;
    const float answers[]{holder.position.x, holder.position.y, holder.position.z, 0, 1, 0, holder.velocity.x, holder.velocity.y, holder.velocity.z};
    for (u32 i = 0; i < std::size(answers); ++i)
        if (question.answers[i])
            std::fill_n(question.answers[i], question.lanes, answers[i]);
}

void cast_ray(const Question& question) { question.world->cast(question); }
void feel_wind(const Question& question) { question.world->feel_wind(question); }
void feel_stir(const Question& question) { question.world->feel_stir(question); }
void ask_stirred(const Question& question) { question.world->ask_stirred(question); }

constexpr WorldFunction functions[]{
    {"", {}, 0, {}, {}, true, tell_event, true},
    {"", {}, 0, ticket, {}, true, play_effect<Played::Deed::Begins>, false},
    {"", {}, 0, {}, {}, true, play_effect<Played::Deed::Follows>, false},
    {"", {}, 0, {}, {}, true, play_effect<Played::Deed::Ends>, false},
    {"ray", ray_takes, 2, ray_answers, ray_names, false, cast_ray, true},
    {"wind_at", place, 1, way, {}, false, feel_wind, false},
    {"stir_at", place, 1, way, {}, false, feel_stir, true},
    {"is_stirred", ball, 2, yes_or_no, {}, false, ask_stirred, true},
    {"on_body", place, 1, body_answers, body_names, false, feel_body, false},
};
} // namespace

const WorldFunction& world_function(const u32 number) { return functions[number]; }

u32 find_world_function(const std::string_view name)
{
    const auto found = std::ranges::find(functions, name, &WorldFunction::name);
    return found == std::end(functions) ? no_node : u32(found - std::begin(functions));
}
} // namespace effects
