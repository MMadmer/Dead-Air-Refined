// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundLevels.h"

#include <numbers>

namespace
{
constexpr u32 POINTS = 3; // between two samples a peak is looked for at

// Beside samples that are lower than that share of the highest found so far there is no higher point between.
constexpr float WORTH_A_LOOK = .5f;

// The wave between two samples: a windowed sinc for each of the points.
using Interpolator = std::array<std::array<float, 12>, POINTS>;

Interpolator make_interpolator()
{
    Interpolator weights;
    for (u32 point = 0; point < POINTS; ++point)
    {
        constexpr double pi = std::numbers::pi;
        const double at = double(weights[point].size() / 2 - 1) + double(point + 1) / (POINTS + 1);
        double sum = 0.;
        for (u32 i = 0; i < weights[point].size(); ++i)
        {
            const double x = double(i) - at;
            const double window = std::cos(pi * x / double(weights[point].size()));
            const double weight = std::sin(pi * x) / (pi * x) * window * window;
            weights[point][i] = float(weight);
            sum += weight;
        }
        for (float& weight : weights[point])
            weight = float(weight / sum);
    }
    return weights;
}
} // namespace

// The two filters of ITU-R BS.1770 for any rate: the shelf of the head and the high-pass.
void SoundLevels::start(u32 rate, u32 channels)
{
    m_channels = std::clamp(channels, 1u, CHANNELS);
    m_memory = {};
    const auto warped = [rate](double frequency) { return std::tan(std::numbers::pi * frequency / rate); };
    {
        const double k = warped(1681.974450955533), q = .7071752369554196;
        const double high = std::pow(10., 3.999843853973347 / 20.), band = std::pow(high, .4996667741545416);
        const double a0 = 1. + k / q + k * k;
        m_shelf = { (high + band * k / q + k * k) / a0, 2. * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
            2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0 };
    }
    {
        const double k = warped(38.13547087602444), q = .5003270373238773;
        const double a0 = 1. + k / q + k * k;
        m_rumble = { 1., -2., 1., 2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0 };
    }
}

void SoundLevels::measure(std::span<const float> samples, std::span<SoundLevel> slices)
{
    const size_t frames = samples.size() / m_channels;
    for (size_t i = 0; i < slices.size(); ++i)
    {
        const size_t from = frames * i / slices.size(), until = frames * (i + 1) / slices.size();
        slices[i] = slice(samples.subspan(from * m_channels, (until - from) * m_channels));
    }
}

SoundLevel SoundLevels::slice(std::span<const float> samples)
{
    static const Interpolator between = make_interpolator();
    static_assert(std::tuple_size_v<Interpolator::value_type> == TAPS);

    double energy = 0.;
    float peak = 0.f;
    for (u32 c = 0; c < m_channels; ++c)
    {
        Channel& channel = m_memory[c];
        std::array<float, TAPS>& last = channel.last;
        for (size_t i = c; i < samples.size(); i += m_channels)
        {
            const float x = samples[i];
            const double heard = channel.rumble.pass(m_rumble, channel.shelf.pass(m_shelf, x));
            energy += heard * heard;

            std::copy(last.begin() + 1, last.end(), last.begin());
            last.back() = x;
            const float near_by = std::max(std::abs(last[TAPS / 2 - 1]), std::abs(last[TAPS / 2]));
            peak = std::max(peak, near_by);
            if (near_by <= peak * WORTH_A_LOOK)
                continue;
            for (const auto& weights : between)
            {
                float value = 0.f;
                for (u32 k = 0; k < TAPS; ++k)
                    value += last[k] * weights[k];
                peak = std::max(peak, std::abs(value));
            }
        }
    }
    const size_t frames = samples.size() / m_channels;
    return { frames ? float(energy / double(frames)) : 0.f, peak };
}

SoundLevel level_ahead(std::span<const SoundLevel> slices, float at, float ahead, bool looped)
{
    SoundLevel loudest;
    if (slices.empty())
        return loudest;
    const size_t count = slices.size();
    const size_t first = size_t(std::max(at, 0.f) * float(count));
    const size_t last = size_t(std::max(at + ahead, 0.f) * float(count));
    for (size_t i = first; i <= last && i < first + count; ++i)
    {
        if (i >= count && !looped)
            break;
        loudest.take_louder(slices[i % count]);
    }
    return loudest;
}
