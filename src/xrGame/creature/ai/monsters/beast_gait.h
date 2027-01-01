// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a beast goes, in numbers: which of two gaits a speed is for, what a turn costs of the speed and what it does to
// the body.
#pragma once

#include "xrCore/Animation/Gait.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace beast
{
// configs\engine\beast_gait.ltx; the angles are in radians here.
struct Going
{
    float gait_slack;
    float turn_ahead, turn_aside, turn_back;
    float kept_aside, kept_back;
    float turns_tighter;
    float lean_share, lean_most;
    float hard_braking;

    void Read(const Tuning::Section& in)
    {
        in(gait_slack, "gait_slack");
        in(turn_ahead, "turn_ahead", 0.f, 170.f);
        in(turn_aside, "turn_aside", turn_ahead + 1.f, 175.f);
        in(turn_back, "turn_back", turn_aside + 1.f, 180.f);
        for (float* const angle : {&turn_ahead, &turn_aside, &turn_back})
            *angle = deg2rad(*angle);
        in(kept_aside, "kept_aside");
        in(kept_back, "kept_back");
        in(turns_tighter, "turns_tighter");
        in(lean_share, "lean_share");
        in(lean_most, "lean_most", 0.f);
        lean_most = deg2rad(lean_most);
        in(hard_braking, "hard_braking", EPS_L);
    }
};
inline const Tuning::Table<Going> going{"engine_beast_gait"};

// The speeds a gait is fit for, metres a second.
struct Speeds
{
    float least{}, most{};
};

// What a clip that goes so fast covers by its rate and by the length of its steps.
inline Speeds speeds_of(const float clip)
{
    const gait::PaceRules& pace = *gait::g_pace;
    return {clip * pace.least_rate * pace.least_stride, clip * pace.most_rate * pace.most_stride};
}

// Whether the faster of two gaits is the one for a speed. The one that is asked for has its way where it is fit, and the
// one that is shown is not left for a trifle.
inline bool goes_fast(const Speeds& slow, const Speeds& fast, const float speed, const bool asks_fast,
    const std::optional<bool> shows_fast = {})
{
    const float slack = going->gait_slack;
    const auto fit = [&](const bool of_fast) {
        const Speeds& speeds = of_fast ? fast : slow;
        const float more = shows_fast == of_fast ? slack : 0.f;
        return speeds.least * (1.f - more) <= speed && speed <= speeds.most * (1.f + more);
    };
    if (fit(asks_fast))
        return asks_fast;
    if (fit(!asks_fast))
        return !asks_fast;
    const float border = std::sqrt(std::max(slow.most, 0.f) * std::max(fast.least, 0.f));
    return speed > border * (!shows_fast ? 1.f : *shows_fast ? 1.f - slack : 1.f + slack);
}

// How much of its speed a body keeps that has yet to turn by so much to where it goes: it goes on, and never backwards
// at a run.
inline float kept_in_turn(const float angle)
{
    const Going& by = *going;
    const float away = std::abs(angle);
    if (away <= by.turn_ahead)
        return 1.f;
    if (away <= by.turn_aside)
        return 1.f + (by.kept_aside - 1.f) * (away - by.turn_ahead) / (by.turn_aside - by.turn_ahead);
    return by.kept_aside +
        (by.kept_back - by.kept_aside) * std::min((away - by.turn_aside) / (by.turn_back - by.turn_aside), 1.f);
}

// How many times as quickly as at its full speed a body turns: the slower it goes, the tighter.
inline float tighter(const float speed, const float full)
{
    return full > EPS_L ? 1.f + going->turns_tighter * (1.f - clampr(speed / full, 0.f, 1.f)) : 1.f;
}

// How far a body leans into its turn, radians to the side it turns to: by what the turn pulls it with against its weight.
inline float lean(const float speed, const float spin)
{
    constexpr float weight = 9.81f; // metres a second squared
    return clampr(going->lean_share * std::atan(speed * spin / weight), -going->lean_most, going->lean_most);
}
} // namespace beast
