// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Engine.h"

// The light an open fire throws, as it changes from moment to moment (docs/dead-air/FIRE_LIGHT.md).
// A buoyant flame puffs: a ring vortex forms at its base and lifts the top of the flame off at
// f = 1.5 / sqrt(D) Hz, D the fuel bed's diameter in metres (Cetegen and Ahmed, 1993) - about 2 Hz
// for a campfire. Over that the turbulence of the burning gas flickers it, weaker the faster (open-fire
// radiometry falls smoothly towards 20 Hz), and the fuel and the air drift it slowly. A taller flame
// is brighter, yellower and its light stands higher; a sinking one dims and reddens.
struct FireLightState
{
    // The light's colour is multiplied by this; its mean over time is 1.
    float brightness{1.f};
    // The light's range is multiplied by this (the square root of the brightness).
    float reach{1.f};
    // -1..1: how far the colour leans to red (below 0) or yellow (above 0).
    float warmth{};
    // Where the flame's centre of light stands off its rest, m.
    Fvector offset{};
};

// The fire's light at `time` (s). `seed` keeps two fires out of step; `diameter` is the fuel bed's, m.
ENGINE_API FireLightState FireLight(float time, u32 seed, float diameter);

// A colour as the fire's state makes it: brighter or dimmer, yellower or redder.
ENGINE_API void FireLightTint(Fcolor& color, const FireLightState& state);
