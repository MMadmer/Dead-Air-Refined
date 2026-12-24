// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrSound/Sound.h"

// The rain the listener stands in: it falls on every side of him, and is heard from where that side is open; what falls
// on the roof over him is heard from the roof, as loud as what the roof is made of lets it be.
class CRainSound
{
    static constexpr u32 SIDES = 6, DROPS = 3;

    ref_sound m_outside[SIDES];
    ref_sound m_on_roof[DROPS];

    // Each at a place of its own in the recording: together they are one rain, not one sound from many places.
    static void begin(std::span<ref_sound> sounds, u32 flags);

public:
    void create();
    void destroy();

    void play();
    void stop();
    [[nodiscard]] bool plays() const { return m_outside[0]._feedback(); }
    // `volume` is the rain's own, under the open sky.
    void update(float volume);
};
