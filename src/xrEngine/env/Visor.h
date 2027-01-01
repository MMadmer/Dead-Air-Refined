// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The glass in front of the eye: how hard it is wetted and the hand that goes across it. The water itself lives in a render
// target the renderer steps (phase_visor_drops); the game's mask driver, the actor's dive and the console write here.
#pragma once

#include "xrCore/Tuning.h"
#include "xrPhoto/Look.h"

#include <algorithm>

namespace env
{
// The hand that goes across the glass.
struct VisorHand
{
    int direction;
    Fvector2 takes; // seconds
    float waits; // seconds
    void Read(const Tuning::Section& in)
    {
        in(direction, "direction", -1, 1);
        in(takes, "takes", 0.001f, 60.f);
        in(waits, "waits", 0.f);
    }
};
inline const Tuning::Table<VisorHand> g_visor_hand{"engine_visor_hand"};

struct Visor
{
    // What wets it, 0..1, the wetter of the two: the rain as the mask's driver says it (visor_rate; negative until it has
    // spoken, r2_lenswater_val stands in for it then) and the head coming out of the water.
    float rate{-1.f};
    float dunk{};
    // Whether there is a mask with its HUD up (visor_worn): 1 or 0, negative until its driver has spoken. A rate of zero is
    // a mask in dry weather, whose water runs off; no mask is no water at all.
    int worn{-1};
    // For the tests, whose actor wears no mask: a rate held whatever the drivers say, negative without one, and the radius in
    // millimetres of a drop held at the centre of the glass, 0 for none.
    float held_rate{-1.f};
    float held_drop{};
    // The hand: when it reaches the glass by Device.fTimeGlobal, negative while there has been none, and the seconds it
    // takes to cross.
    float wipe_start{-1.f};
    float wipe_length{1.f};

    // Whether the water on the glass exists at all, to be stepped and drawn.
    bool Glass() const { return !photo::g_look.on && (worn != 0 || held_rate >= 0.f || held_drop > 0.f); }

    // Where the hand is, 0..1 across the glass: 0 before it reaches it and 1 when it is over or there is none.
    float WipePhase(float now) const
    {
        return wipe_start < 0.f ? 1.f : std::clamp((now - wipe_start) / wipe_length, 0.f, 1.f);
    }
    bool WipeReached(float now) const { return wipe_start >= 0.f && now >= wipe_start; }

    // A hand across the glass, seconds from now: the cleaning item is drawn first. One sweep at a time - a held key asks
    // for it every frame, and a sweep begun anew each time would clean nothing.
    void Wipe(float now, float delay, float length)
    {
        if (wipe_start >= 0.f && now < wipe_start + wipe_length)
            return;
        wipe_length = std::clamp(length, g_visor_hand->takes.x, g_visor_hand->takes.y);
        wipe_start = now + std::clamp(delay, 0.f, g_visor_hand->waits);
    }
};
} // namespace env
