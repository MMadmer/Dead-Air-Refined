// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Turns.h"

#include <cmath>
#include <initializer_list>
#include <optional>
#include <utility>

namespace Nav
{
namespace
{
// Of lengths on a circle of the radius one.
constexpr float TurnSlack = 1e-5f;

enum class To : s8
{
    Right = -1,
    Ahead = 0,
    Left = 1,
};

// From the origin, where the x axis is ahead, to a pose, on a circle of the radius one.
struct Goal
{
    float x, y, heading;

    float sin() const { return std::sin(heading); }
    float cos() const { return std::cos(heading); }
};

struct Polar
{
    float length, angle;
};
Polar polar(const float x, const float y) { return {std::hypot(x, y), std::atan2(y, x)}; }
float around(const float angle) { return std::remainder(angle, PI_MUL_2); }
bool is_ahead(const float length) { return length >= -TurnSlack; }
bool is_back(const float length) { return length <= TurnSlack; }

using Lengths = svector<float, 5>;
using Solution = std::optional<Lengths>;

Solution lengths(const std::initializer_list<float> values)
{
    Lengths result;
    for (const float value : values)
        result.push_back(value);
    return result;
}

// The formulas of the paper, by their numbers in it.
Solution left_ahead_left(const Goal& goal) // 8.1
{
    const auto [u, t] = polar(goal.x - goal.sin(), goal.y - 1.f + goal.cos());
    const float v = around(goal.heading - t);
    return is_ahead(t) && is_ahead(v) ? lengths({t, u, v}) : std::nullopt;
}

Solution left_ahead_right(const Goal& goal) // 8.2
{
    const auto [far, angle] = polar(goal.x + goal.sin(), goal.y - 1.f - goal.cos());
    if (far < 2.f)
        return std::nullopt;
    const float u = std::sqrt(far * far - 4.f);
    const float t = around(angle + std::atan2(2.f, u)), v = around(t - goal.heading);
    return is_ahead(t) && is_ahead(v) ? lengths({t, u, v}) : std::nullopt;
}

Solution left_right_left(const Goal& goal) // 8.3 and 8.4
{
    const auto [far, angle] = polar(goal.x - goal.sin(), goal.y - 1.f + goal.cos());
    if (far > 4.f)
        return std::nullopt;
    const float u = -2.f * std::asin(far / 4.f);
    const float t = around(angle + u / 2.f + PI), v = around(goal.heading - t + u);
    return is_ahead(t) ? lengths({t, u, v}) : std::nullopt;
}

// The first and the last arc when the two between them are known.
std::pair<float, float> outer(const float u, const float v, const float x, const float y, const float heading)
{
    const float both = around(u - v);
    const float a = std::sin(u) - std::sin(both), b = std::cos(u) - std::cos(both) - 1.f;
    const float angle = std::atan2(y * a - x * b, x * a + y * b);
    const bool other_side = 2.f * (std::cos(both) - std::cos(v) - std::cos(u)) + 3.f < 0.f;
    const float t = around(other_side ? angle + PI : angle);
    return {t, around(t - u + v - heading)};
}

Solution left_right_and_back(const Goal& goal) // 8.7
{
    const float x = goal.x + goal.sin(), y = goal.y - 1.f - goal.cos();
    const float part = (2.f + std::hypot(x, y)) / 4.f;
    if (part > 1.f)
        return std::nullopt;
    const float u = std::acos(part);
    const auto [t, v] = outer(u, -u, x, y, goal.heading);
    return is_ahead(t) && is_back(v) ? lengths({t, u, -u, v}) : std::nullopt;
}

Solution left_back_and_ahead(const Goal& goal) // 8.8
{
    const float x = goal.x + goal.sin(), y = goal.y - 1.f - goal.cos();
    const float part = (20.f - x * x - y * y) / 16.f;
    if (part < 0.f || part > 1.f)
        return std::nullopt;
    const float u = -std::acos(part);
    const auto [t, v] = outer(u, u, x, y, goal.heading);
    return is_ahead(t) && is_ahead(v) ? lengths({t, u, u, v}) : std::nullopt;
}

Solution left_quarter_straight_left(const Goal& goal) // 8.9
{
    const auto [far, angle] = polar(goal.x - goal.sin(), goal.y - 1.f + goal.cos());
    if (far < 2.f)
        return std::nullopt;
    const float side = std::sqrt(far * far - 4.f), u = 2.f - side;
    const float t = around(angle + std::atan2(side, -2.f)), v = around(goal.heading - PI_DIV_2 - t);
    return is_ahead(t) && is_back(u) && is_back(v) ? lengths({t, -PI_DIV_2, u, v}) : std::nullopt;
}

Solution left_quarter_straight_right(const Goal& goal) // 8.10
{
    const auto [far, t] = polar(1.f + goal.cos() - goal.y, goal.x + goal.sin());
    if (far < 2.f)
        return std::nullopt;
    const float u = 2.f - far, v = around(t + PI_DIV_2 - goal.heading);
    return is_ahead(t) && is_back(u) && is_back(v) ? lengths({t, -PI_DIV_2, u, v}) : std::nullopt;
}

Solution left_quarter_straight_quarter_right(const Goal& goal) // 8.11
{
    const float x = goal.x + goal.sin(), y = goal.y - 1.f - goal.cos(), far = std::hypot(x, y);
    if (far < 2.f)
        return std::nullopt;
    const float u = 4.f - std::sqrt(far * far - 4.f);
    if (!is_back(u))
        return std::nullopt;
    const float t = around(std::atan2((4.f - u) * x - 2.f * y, -2.f * x + (u - 4.f) * y)), v = around(t - goal.heading);
    return is_ahead(t) && is_ahead(v) ? lengths({t, -PI_DIV_2, u, -PI_DIV_2, v}) : std::nullopt;
}

struct Word
{
    Solution (*solve)(const Goal& goal);
    std::array<To, 5> to;
    bool from_the_end; // gone the other way round it is another one
};

constexpr To L = To::Left, S = To::Ahead, R = To::Right;
constexpr Word Words[]{
    {left_ahead_left, {L, S, L}, false},
    {left_ahead_right, {L, S, R}, false},
    {left_right_left, {L, R, L}, true},
    {left_right_and_back, {L, R, L, R}, false},
    {left_back_and_ahead, {L, R, L, R}, false},
    {left_quarter_straight_left, {L, R, S, L}, true},
    {left_quarter_straight_right, {L, R, S, R}, true},
    {left_quarter_straight_quarter_right, {L, R, S, L, R}, false},
};

// Calls `found` with every one of them.
template <typename Found>
void for_every_turns(const RoadPose& from, const RoadPose& to, const float radius, const Found& found)
{
    const float x = (to.x - from.x) / radius, z = (to.z - from.z) / radius;
    const Goal goal{x * from.ahead_x() + z * from.ahead_z(), z * from.ahead_x() - x * from.ahead_z(),
        turned(from.heading, to.heading)};
    const Goal from_the_end{
        goal.x * goal.cos() + goal.y * goal.sin(), goal.x * goal.sin() - goal.y * goal.cos(), goal.heading};
    for (const Word& word : Words)
        for (const bool reversed : {false, true})
        {
            if (reversed && !word.from_the_end)
                break;
            const Goal& seen = reversed ? from_the_end : goal;
            // Backwards is the same seen in one mirror, to the right is the same seen in the other.
            for (const float direction : {1.f, -1.f})
                for (const float side : {1.f, -1.f})
                {
                    const Solution solution =
                        word.solve({seen.x * direction, seen.y * side, seen.heading * direction * side});
                    if (!solution)
                        continue;
                    Turns turns;
                    for (u32 i = 0; i < solution->size(); ++i)
                        if (const float length = (*solution)[i] * direction * radius; std::abs(length) > TurnSlack * radius)
                            turns.push_back({float(word.to[i]) * side / radius, length});
                    if (reversed)
                        std::reverse(turns.begin(), turns.end());
                    found(turns);
                }
        }
}
} // namespace

RoadPose follow(const RoadPose& from, const Turn& turn)
{
    const float angle = turn.curvature * turn.length;
    // The chord of the arc, which leads half the turn aside.
    const float half = angle / 2.f, chord = turn.length * (std::abs(half) > 1e-4f ? std::sin(half) / half : 1.f);
    return {from.x + chord * std::cos(from.heading + half), from.z + chord * std::sin(from.heading + half),
        std::remainder(from.heading + angle, PI_MUL_2)};
}

float cost_of(const Turns& turns, const TurnsTaste& taste)
{
    float cost = 0.f;
    for (u32 i = 0; i < turns.size(); ++i)
    {
        const float length = turns[i].length;
        cost += length < 0.f ? -length * taste.backwards : length;
        if (i && (turns[i - 1].length < 0.f) != (length < 0.f))
            cost += taste.change;
    }
    return cost;
}

void turns_between(const RoadPose& from, const RoadPose& to, const float radius, AllTurns& all)
{
    all.clear();
    for_every_turns(from, to, radius, [&](const Turns& turns) { all.push_back(turns); });
}

float cost_between(const RoadPose& from, const RoadPose& to, const float radius, const TurnsTaste& taste)
{
    float cheapest = flt_max;
    for_every_turns(from, to, radius, [&](const Turns& turns) { cheapest = std::min(cheapest, cost_of(turns, taste)); });
    return cheapest;
}
} // namespace Nav
