// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Sound.h"
#include "SoundAcoustics.h"
#include "SoundPace.h"

#include "xrCore/_random.h"

#include <array>

class SoundGeometry;

// How the open air is heard where the listener stands: how much of it comes in from each side, through what is open and
// through the walls, and from where; and what roof is over him. A few rays a frame.
class SoundSky
{
public:
    void reset() { *this = {}; }
    void update(const SoundGeometry& geometry, const Fvector& listener, float dt);

    // What a sound of the open air that comes from there lacks, in decibels, and where it is heard from.
    [[nodiscard]] SoundBands loss(const Fvector& direction) const;
    [[nodiscard]] Fvector direction(const Fvector& straight) const;
    // From everywhere together.
    [[nodiscard]] SoundBands loss() const { return m_all; }

    [[nodiscard]] const SoundRoof& roof() const { return m_roof; }
    [[nodiscard]] u32 rays() const { return m_rays; }

private:
    static constexpr u32 SIDES = 6, OVERHEAD = SIDES, PARTS = SIDES + 1;
    static constexpr u32 ACROSS = 4, UPWARD = 4, RAYS_OF_A_PART = ACROSS * UPWARD, RAYS = PARTS * RAYS_OF_A_PART;

    struct Part
    {
        SoundBands energy; // of what there is outside
        float open{};      // the share of the part nothing stands in
        Fvector from{};    // the middle of what is open, zero where nothing is
    };
    // Of a direction: the two sides it lies between and the sky overhead.
    struct Blend
    {
        u32 side, next;
        float between, up;
    };

    Pcg32 m_random{ 0x536b79 };
    u32 m_done{}, m_rays{};
    bool m_known{};
    SoundPace m_pace;
    // Where the listener stood when he moved last, the level as it was then, and the rays until all is asked from there.
    Fvector m_at{};
    u32 m_state{}, m_to_ask{};
    std::array<Part, PARTS> m_parts, m_aim, m_sum;
    SoundBands m_all;
    SoundRoof m_roof, m_roof_aim, m_roof_sum;

    [[nodiscard]] static Blend blend(const Fvector& direction);
    void trace(const SoundGeometry& geometry, const Fvector& from, u32 ray);
    void finish();
    void follow(float share);
};
