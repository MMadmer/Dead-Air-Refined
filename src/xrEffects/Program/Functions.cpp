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
constexpr FunctionValue place[]{{Kind::Float, 3}}, way[]{{Kind::Float, 3}};

// From one point to another: whether something stands between them, how far on the way, where, how it is turned and what
// it is made of.
constexpr FunctionValue ray_takes[]{{Kind::Float, 3}, {Kind::Float, 3}};
constexpr FunctionValue ray_answers[]{{Kind::Truth, 1}, {Kind::Float, 1}, {Kind::Float, 3}, {Kind::Float, 3}, {Kind::Int, 1}};
constexpr std::string_view ray_names[]{"hit", "share", "position", "normal", "material"};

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

void play_effect(const Question& question)
{
    for (u32 lane = 0; lane < question.lanes; ++lane)
        if (question.asked[lane])
        {
            Played& played = question.teller->played.emplace_back();
            played.child = u32(reinterpret_cast<const s32*>(question.arguments[0])[lane]);
            float* const numbers = played.numbers;
            for (u32 i = 0; i < std::size(played.numbers); ++i)
                numbers[i] = question.arguments[1 + i][lane];
        }
}

void cast_ray(const Question& question) { question.world->cast(question); }
void feel_wind(const Question& question) { question.world->feel_wind(question); }

constexpr WorldFunction functions[]{
    {"", {}, {}, {}, true, tell_event, true},
    {"", {}, {}, {}, true, play_effect, true},
    {"ray", ray_takes, ray_answers, ray_names, false, cast_ray, false},
    {"wind_at", place, way, {}, false, feel_wind, false},
};
} // namespace

const WorldFunction& world_function(const u32 number) { return functions[number]; }

u32 find_world_function(const std::string_view name)
{
    const auto found = std::ranges::find(functions, name, &WorldFunction::name);
    return found == std::end(functions) ? no_node : u32(found - std::begin(functions));
}
} // namespace effects
