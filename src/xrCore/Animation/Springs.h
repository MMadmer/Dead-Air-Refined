// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

// Springs in closed form: exact for a step of any length, so they behave alike at any frame rate and never blow up.
namespace springs
{
// A value drawn to a goal. `T` is a number or a vector.
template <typename T>
struct State
{
    T value{};
    T speed{};
};

template <typename T>
T mixed(const T& a, const float by_a, const T& b, const float by_b)
{
    if constexpr (std::is_same_v<T, float>)
        return a * by_a + b * by_b;
    else
    {
        T made;
        made.mul(a, by_a);
        made.mad(b, by_b);
        return made;
    }
}

// Swings `frequency` times a second (without damping) and settles by `damping`: 1 comes to the goal without passing it.
template <typename T>
void swing(State<T>& state, const T& goal, const float frequency, const float damping, const float seconds)
{
    if (seconds <= 0.f || frequency <= 0.f)
        return;
    const float omega = PI_MUL_2 * frequency;
    const T away = mixed(state.value, 1.f, goal, -1.f);
    const T from = state.speed;
    if (damping >= 0.999f)
    {
        const float fall = std::exp(-omega * seconds);
        const T pull = mixed(from, 1.f, away, omega);
        state.value = mixed(goal, 1.f, mixed(away, 1.f, pull, seconds), fall);
        state.speed = mixed(from, fall, pull, -omega * seconds * fall);
        return;
    }
    const float damped = std::max(damping, 0.f), loss = damped * omega, beat = omega * std::sqrt(1.f - damped * damped);
    const float fall = std::exp(-loss * seconds), cosine = std::cos(beat * seconds), sine = std::sin(beat * seconds) / beat;
    const T side = mixed(from, 1.f, away, loss);
    state.value = mixed(goal, 1.f, mixed(away, cosine, side, sine), fall);
    state.speed = mixed(from, fall * cosine, mixed(away, omega * omega, from, loss), -fall * sine);
}

// The share of the way to a goal that is made in this time, `rate` a second.
inline float share(const float rate, const float seconds) { return 1.f - std::exp(-rate * seconds); }
} // namespace springs
