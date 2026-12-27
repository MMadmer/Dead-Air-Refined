// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Springs in closed form against the same springs gone through in very small steps, and any split of the time against the
// whole of it.
#include "xrCore/xrCore.h"

#include "xrCore/Animation/Springs.h"

#include "check.h"

#include <algorithm>
#include <cmath>

namespace
{
// What the closed form stands for, step by step.
springs::State<double> stepped(springs::State<double> state, const double goal, const double frequency, const double damping,
    const double seconds)
{
    constexpr int steps = 200000;
    const double omega = 2.0 * 3.14159265358979 * frequency, step = seconds / steps;
    const auto pull = [&](const double value, const double speed) {
        return -omega * omega * (value - goal) - 2.0 * damping * omega * speed;
    };
    for (int i = 0; i < steps; ++i)
    {
        const double middle = state.speed + 0.5 * step * pull(state.value, state.speed);
        state.value += step * middle;
        state.speed += step * pull(state.value - 0.5 * step * middle, middle);
    }
    return state;
}
} // namespace

TEST(springs, the_closed_form_is_the_spring)
{
    for (const float damping : {0.f, 0.15f, 0.5f, 0.9f, 1.f})
        for (const float frequency : {0.7f, 3.f})
            for (const float seconds : {0.02f, 0.3f, 1.1f})
            {
                springs::State<float> state{1.5f, -4.f};
                springs::swing(state, 0.25f, frequency, damping, seconds);
                const springs::State<double> wanted = stepped({1.5, -4.0}, 0.25, frequency, damping, seconds);
                CHECK_NEAR(state.value, wanted.value, 2e-3, "damping %g, %g a second, %g s", damping, frequency, seconds);
                CHECK_NEAR(state.speed, wanted.speed, 2e-2, "damping %g, %g a second, %g s", damping, frequency, seconds);
            }
}

TEST(springs, any_split_of_the_time_leads_to_the_same)
{
    tests::Random random;
    for (int i = 0; i < 200; ++i)
    {
        const Fvector goal{random(-2.f, 2.f), random(-2.f, 2.f), random(-2.f, 2.f)};
        const springs::State<Fvector> began{{random(-2.f, 2.f), random(-2.f, 2.f), random(-2.f, 2.f)},
            {random(-9.f, 9.f), random(-9.f, 9.f), random(-9.f, 9.f)}};
        const float frequency = random(0.3f, 5.f), damping = random(0.f, 1.2f), seconds = random(0.05f, 1.f);
        springs::State<Fvector> whole = began, parts = began;
        springs::swing(whole, goal, frequency, damping, seconds);
        float left = seconds;
        while (left > 0.f)
        {
            const float part = std::min(left, random(0.001f, 0.07f));
            springs::swing(parts, goal, frequency, damping, part);
            left -= part;
        }
        CHECK(whole.value.similar(parts.value, 2e-3f), "damping %g, %g a second, %g s", damping, frequency, seconds);
        CHECK(whole.speed.similar(parts.speed, 3e-2f), "damping %g, %g a second, %g s", damping, frequency, seconds);
    }
}

TEST(springs, a_damped_one_comes_to_rest_without_passing_the_goal)
{
    springs::State<float> state{1.f, 0.f};
    for (int i = 0; i < 300; ++i)
    {
        const float before = state.value;
        springs::swing(state, 0.f, 2.f, 1.f, 0.01f);
        CHECK(state.value >= 0.f && state.value <= before);
    }
    CHECK_NEAR(state.value, 0.f, 1e-4f);
    CHECK_NEAR(state.speed, 0.f, 1e-3f);
}

TEST(springs, nothing_blows_up)
{
    // A frame that lasted for a minute, a goal far away, a damping below nothing.
    for (const float damping : {-3.f, 0.f, 0.4f, 1.f, 5.f})
    {
        springs::State<float> state{1000.f, -1000.f};
        springs::swing(state, -1000.f, 10.f, damping, 60.f);
        CHECK(std::isfinite(state.value) && std::isfinite(state.speed), "damping %g", damping);
        CHECK(std::fabs(state.value) < 5000.f, "damping %g: %g", damping, state.value);
    }
    springs::State<float> still{2.f, 3.f};
    springs::swing(still, 0.f, 2.f, 0.5f, 0.f);
    springs::swing(still, 0.f, 0.f, 0.5f, 1.f);
    CHECK(still.value == 2.f && still.speed == 3.f);
}

TEST(springs, a_share_is_of_the_time_not_of_the_frames)
{
    float whole = 1.f, parts = 1.f;
    whole -= whole * springs::share(12.f, 0.2f);
    for (int i = 0; i < 48; ++i)
        parts -= parts * springs::share(12.f, 0.2f / 48.f);
    CHECK_NEAR(whole, parts, 1e-5f);
    CHECK(springs::share(12.f, 0.f) == 0.f);
}
