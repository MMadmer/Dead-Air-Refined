// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundLevels.h"

#include <numbers>

namespace
{
constexpr u32 TAPS = 12;
static_assert(TAPS == SoundLevels::BEFORE + 1);

// The wave a quarter, a half and three quarters of the way between two samples, each told by the TAPS samples around it
// with a windowed sinc. The quarters mirror one another, and the half itself: with the sum and the difference of two samples
// as far from either end, the half is `half` of the sums, and the quarters are `sums` of the sums more or less `differences`
// of the differences.
struct PeakWeights
{
    std::array<float, TAPS / 2> half, sums, differences;
};

PeakWeights make_weights()
{
    const auto weights_of = [](double part) {
        std::array<double, TAPS> weights;
        const double at = double(TAPS / 2 - 1) + part;
        double sum = 0.;
        for (u32 i = 0; i < TAPS; ++i)
        {
            constexpr double pi = std::numbers::pi;
            const double x = double(i) - at;
            const double window = std::cos(pi * x / double(TAPS));
            weights[i] = std::sin(pi * x) / (pi * x) * window * window;
            sum += weights[i];
        }
        for (double& weight : weights)
            weight /= sum;
        return weights;
    };
    const std::array<double, TAPS> quarter = weights_of(.25), half = weights_of(.5);
    PeakWeights weights;
    for (u32 i = 0; i < TAPS / 2; ++i)
    {
        weights.half[i] = float(half[i]);
        weights.sums[i] = float((quarter[i] + quarter[TAPS - 1 - i]) / 2.);
        weights.differences[i] = float((quarter[i] - quarter[TAPS - 1 - i]) / 2.);
    }
    return weights;
}

// Beside samples no higher than that share of the highest found so far no point between them is looked for.
constexpr float WORTH_A_LOOK = .5f;
// So many places between samples are looked at together, against one highest.
constexpr size_t GROUP = 16;

float highest_of(__m128 v)
{
    v = _mm_max_ps(v, _mm_movehl_ps(v, v));
    return _mm_cvtss_f32(_mm_max_ss(v, _mm_shuffle_ps(v, v, 1)));
}

// The higher of `peak` and of the `count` places that lie in the middle of TAPS samples, the first of them at wave[0]. Reads
// up to the next whole group of places.
float highest(const float* wave, size_t count, float peak)
{
    static const PeakWeights weights = make_weights();
    const __m128 no_sign = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    const auto positive = [no_sign](__m128 v) { return _mm_and_ps(v, no_sign); };
    const auto between = [&](const float* at) {
        __m128 half = _mm_setzero_ps(), sums = half, differences = half;
        for (u32 k = 0; k < TAPS / 2; ++k)
        {
            const __m128 left = _mm_loadu_ps(at + k), right = _mm_loadu_ps(at + TAPS - 1 - k), sum = _mm_add_ps(left, right);
            half = _mm_add_ps(half, _mm_mul_ps(sum, _mm_set1_ps(weights.half[k])));
            sums = _mm_add_ps(sums, _mm_mul_ps(sum, _mm_set1_ps(weights.sums[k])));
            differences = _mm_add_ps(differences, _mm_mul_ps(_mm_sub_ps(left, right), _mm_set1_ps(weights.differences[k])));
        }
        return _mm_max_ps(positive(half), _mm_add_ps(positive(sums), positive(differences)));
    };

    for (size_t from = 0; from < count; from += GROUP, wave += GROUP)
    {
        std::array<__m128, GROUP / 4> beside; // the higher of the two samples that each place lies between
        __m128 high = _mm_setzero_ps();
        for (size_t part = 0; part < beside.size(); ++part)
        {
            const float* const middle = wave + part * 4 + TAPS / 2;
            beside[part] = _mm_max_ps(positive(_mm_loadu_ps(middle - 1)), positive(_mm_loadu_ps(middle)));
            if (count - from < GROUP)
            {
                const __m128i left = _mm_set1_epi32(int(count - from) - int(part * 4));
                beside[part] = _mm_and_ps(beside[part], _mm_castsi128_ps(_mm_cmplt_epi32(_mm_setr_epi32(0, 1, 2, 3), left)));
            }
            high = _mm_max_ps(high, beside[part]);
        }
        if (!_mm_movemask_ps(_mm_cmpgt_ps(high, _mm_set1_ps(peak * WORTH_A_LOOK))))
            continue;

        peak = std::max(peak, highest_of(high));
        const __m128 worth = _mm_set1_ps(peak * WORTH_A_LOOK);
        for (size_t part = 0; part < beside.size(); ++part)
            if (const __m128 looked_at = _mm_cmpgt_ps(beside[part], worth); _mm_movemask_ps(looked_at))
                high = _mm_max_ps(high, _mm_and_ps(looked_at, between(wave + part * 4)));
        peak = std::max(peak, highest_of(high));
    }
    return peak;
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
        m_shelf = Pair((high + band * k / q + k * k) / a0, 2. * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
            2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0);
    }
    {
        const double k = warped(38.13547087602444), q = .5003270373238773;
        const double a0 = 1. + k / q + k * k;
        m_rumble = Pair(1., -2., 1., 2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0);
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

// What the ear makes of the next samples: the sum of the squares. Two at a time, each pair told by the pairs before it.
double SoundLevels::Ear::hear(const Pair& shelf, const Pair& rumble, const float* wave, size_t count)
{
    const auto pass = [](const Pair& f, __m128d in, __m128d fed, __m128d told) {
        __m128d own = _mm_add_pd(_mm_mul_pd(f.b0, in), _mm_mul_pd(f.b1, _mm_shuffle_pd(fed, in, 1)));
        own = _mm_add_pd(own, _mm_mul_pd(f.b2, fed));
        own = _mm_add_pd(own, _mm_mul_pd(f.first, _mm_unpacklo_pd(own, own)));
        own = _mm_add_pd(own, _mm_mul_pd(f.before, _mm_unpacklo_pd(told, told)));
        return _mm_add_pd(own, _mm_mul_pd(f.last, _mm_unpackhi_pd(told, told)));
    };
    __m128d x = fed, y = shelved, z = heard, energy = _mm_setzero_pd();
    const auto next = [&](__m128d in) {
        const __m128d out = pass(shelf, in, x, y);
        z = pass(rumble, out, y, z);
        x = in;
        y = out;
    };
    for (; count >= 2; wave += 2, count -= 2)
    {
        next(_mm_cvtps_pd(_mm_castsi128_ps(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(wave)))));
        energy = _mm_add_pd(energy, _mm_mul_pd(z, z));
    }
    if (count)
    {
        // The pairs from here on begin with the sample that was the second of one.
        const __m128d last_x = x, last_y = y, last_z = z;
        next(_mm_set_sd(wave[0]));
        energy = _mm_add_sd(energy, _mm_mul_sd(z, z));
        x = _mm_shuffle_pd(last_x, x, 1);
        y = _mm_shuffle_pd(last_y, y, 1);
        z = _mm_shuffle_pd(last_z, z, 1);
    }
    fed = x, shelved = y, heard = z;
    return _mm_cvtsd_f64(energy) + _mm_cvtsd_f64(_mm_unpackhi_pd(energy, energy));
}

SoundLevel SoundLevels::slice(std::span<const float> samples)
{
    constexpr size_t PART = 256;

    const size_t frames = samples.size() / m_channels;
    double energy = 0.;
    float peak = 0.f;
    for (u32 c = 0; c < m_channels; ++c)
    {
        Channel& channel = m_memory[c];
        for (size_t from = 0; from < frames; from += PART)
        {
            const size_t count = std::min(frames - from, PART);
            alignas(64) std::array<float, BEFORE + PART + GROUP> wave;
            std::ranges::copy(channel.last, wave.begin());
            float* const news = wave.data() + BEFORE;
            const float* const own = samples.data() + from * m_channels + c;
            for (size_t i = 0; i < count; ++i)
                news[i] = own[i * m_channels];
            std::fill_n(news + count, GROUP, 0.f);

            energy += channel.ear.hear(m_shelf, m_rumble, news, count);
            peak = highest(wave.data(), count, peak);
            std::copy_n(wave.data() + count, BEFORE, channel.last.begin());
        }
    }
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
