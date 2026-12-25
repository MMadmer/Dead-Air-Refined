// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <emmintrin.h>
#include <span>

// How loud a slice of a sound is.
struct SoundLevel
{
    float energy{}; // the mean square of what the ear makes of it (ITU-R BS.1770), all channels together
    float peak{};   // the highest point of the wave in any channel, between its samples too

    void take_louder(const SoundLevel& other)
    {
        energy = std::max(energy, other.energy);
        peak = std::max(peak, other.peak);
    }
};

[[nodiscard]] inline float energy_to_loudness(float energy)
{
    return 10.f * std::log10(std::max(energy, 1e-12f)) - .691f;
}

// Measures a sound as it is decoded, so that the mixer knows what comes before it is heard.
class SoundLevels
{
public:
    static constexpr float SLICE = .02f; // seconds, about
    static constexpr u32 BEFORE = 11;    // samples the points between the next ones are told by

    void start(u32 rate, u32 channels);
    // The next samples of the sound, in as many slices of one length as there is room for.
    void measure(std::span<const float> samples, std::span<SoundLevel> slices);

private:
    static constexpr u32 CHANNELS = 2;

    // A filter of the second order, y = b0 x + b1 x' + b2 x" - a1 y' - a2 y", as it makes two samples at once: the second
    // from what the first is made of, which itself is not known yet.
    struct Pair
    {
        __m128d b0, b1, b2, first, last, before;

        Pair() : Pair(0., 0., 0., 0., 0.) {}
        Pair(double b0, double b1, double b2, double a1, double a2)
            : b0(_mm_set1_pd(b0)), b1(_mm_set1_pd(b1)), b2(_mm_set1_pd(b2)), first(_mm_set_pd(-a1, 0.)),
              last(_mm_set_pd(a1 * a1 - a2, -a1)), before(_mm_set_pd(a1 * a2, -a2))
        {}
    };
    // The last two samples that came in, that the shelf made of them and that the high-pass made of those.
    struct Ear
    {
        __m128d fed{}, shelved{}, heard{};

        double hear(const Pair& shelf, const Pair& rumble, const float* wave, size_t count);
    };
    struct Channel
    {
        Ear ear;
        std::array<float, BEFORE> last{};
    };

    u32 m_channels{ 1 };
    Pair m_shelf, m_rumble;
    std::array<Channel, CHANNELS> m_memory;

    [[nodiscard]] SoundLevel slice(std::span<const float> samples);
};

// The loudest slice of those that are heard in the next moment, from `at` on: `at` and `ahead` are shares of the whole.
// What is looped goes on at its beginning.
[[nodiscard]] SoundLevel level_ahead(std::span<const SoundLevel> slices, float at, float ahead, bool looped);
