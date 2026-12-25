// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/world/HitType.h"
#include "xrCore/xrCore.h"

#include <optional>

// How the gamepad shakes: its heavy and its light motor, 0 to 1 and on, and for how long.
struct PadShake
{
    float heavy{};
    float light{};
    float seconds{};
};

// What a hit gives to the hands that hold the gamepad.
PadShake shake_of(ALife::EHitType type, float damage, float impulse, float seconds);

// A blast shakes on for as long as it sounds: strokes that run into each other, the first with both motors, every next one
// with the light motor alone and weaker.
class BlastRumble
{
    float m_light{};
    float m_seconds{}; // of all of it; none when nothing shakes
    float m_begun{};
    float m_next{};

public:
    static constexpr float every = 0.2f; // seconds from stroke to stroke
    static constexpr float stroke = 0.3f;

    // The first stroke of it.
    PadShake begin(const PadShake& blast, float now);
    // The next one, when its time has come.
    std::optional<PadShake> next(float now);
};
