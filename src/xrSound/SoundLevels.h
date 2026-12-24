// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>
#include <array>
#include <cmath>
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

    void start(u32 rate, u32 channels);
    // The next samples of the sound, in as many slices of one length as there is room for.
    void measure(std::span<const float> samples, std::span<SoundLevel> slices);

private:
    static constexpr u32 CHANNELS = 2;
    static constexpr u32 TAPS = 12;

    // A filter of the second order.
    struct Filter
    {
        double b0{}, b1{}, b2{}, a1{}, a2{};
    };
    struct Memory
    {
        double x1{}, x2{}, y1{}, y2{};

        double pass(const Filter& f, double x)
        {
            const double y = f.b0 * x + f.b1 * x1 + f.b2 * x2 - f.a1 * y1 - f.a2 * y2;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
            return y;
        }
    };
    struct Channel
    {
        Memory shelf, rumble;
        std::array<float, TAPS> last{}; // samples, the newest at the end
    };

    u32 m_channels{ 1 };
    Filter m_shelf, m_rumble;
    std::array<Channel, CHANNELS> m_memory;

    [[nodiscard]] SoundLevel slice(std::span<const float> samples);
};

// The loudest slice of those that are heard in the next moment, from `at` on: `at` and `ahead` are shares of the whole.
// What is looped goes on at its beginning.
[[nodiscard]] SoundLevel level_ahead(std::span<const SoundLevel> slices, float at, float ahead, bool looped);
