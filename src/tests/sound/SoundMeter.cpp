// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "SoundMeter.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <numbers>

namespace sound_check
{
namespace
{
constexpr double PI = std::numbers::pi;

float decibels(double power) { return power > 1e-12 ? float(10. * std::log10(power)) : SILENCE; }

struct Biquad
{
    double b0, b1, b2, a1, a2;
    double z1{}, z2{};

    double operator()(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// The two filters of the K weighting, their analogue forms taken to any rate.
Biquad head_filter(double rate)
{
    const double k = std::tan(PI * 1681.974450955533 / rate), q = 0.7071752369554196;
    const double high = std::pow(10., 3.999843853973347 / 20.), band = std::pow(high, 0.4996667741545416);
    const double a0 = 1. + k / q + k * k;
    return {(high + band * k / q + k * k) / a0, 2. * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
        2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0};
}

Biquad low_cut(double rate)
{
    const double k = std::tan(PI * 38.13547087602444 / rate), q = 0.5003270373238773;
    const double a0 = 1. + k / q + k * k;
    return {1., -2., 1., 2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0};
}

double weight(Speaker speaker)
{
    switch (speaker)
    {
    case Speaker::Bass: return 0.;
    case Speaker::SideLeft:
    case Speaker::SideRight: return 1.41;
    default: return 1.;
    }
}

struct Loudness
{
    float whole, loudest;
};

Loudness loudness(const Recording& r)
{
    // Blocks of 400 ms, one every 100 ms.
    const size_t step = r.rate / 10, blocks = r.frames() / step < 4 ? 0 : r.frames() / step - 3;
    std::vector<double> steps(r.frames() / step);
    for (unsigned c = 0; c < r.channels; ++c)
    {
        const double share = weight(speakers(r.channels)[c]);
        Biquad head = head_filter(r.rate), low = low_cut(r.rate);
        for (size_t s = 0, i = c; s < steps.size(); ++s)
        {
            double sum = 0.;
            for (size_t n = 0; n < step; ++n, i += r.channels)
            {
                const double y = low(head(r.samples[i]));
                sum += y * y;
            }
            steps[s] += share * sum / double(step);
        }
    }
    std::vector<double> power(blocks);
    for (size_t b = 0; b < blocks; ++b)
        power[b] = (steps[b] + steps[b + 1] + steps[b + 2] + steps[b + 3]) / 4.;

    const auto lufs = [](double p) { return p > 1e-12 ? float(-0.691 + 10. * std::log10(p)) : SILENCE; };
    const auto mean_above = [&](float gate) {
        double sum = 0.;
        size_t count = 0;
        for (const double p : power)
            if (lufs(p) > gate)
            {
                sum += p;
                ++count;
            }
        return count ? sum / double(count) : 0.;
    };
    const float relative = lufs(mean_above(-70.f)) - 10.f;
    return {lufs(mean_above(std::max(-70.f, relative))),
        power.empty() ? SILENCE : lufs(*std::ranges::max_element(power))};
}

// The peak between the samples: four times the rate through a windowed sinc.
float true_peak(const Recording& r, unsigned channel)
{
    constexpr int HALF = 12, PHASES = 4;
    static const auto taps = [] {
        std::array<std::array<double, 2 * HALF>, PHASES> t{};
        for (int phase = 0; phase < PHASES; ++phase)
        {
            double sum = 0.;
            for (int i = 0; i < 2 * HALF; ++i)
            {
                const double x = i - HALF + 1 - double(phase) / PHASES;
                const double window = .5 + .5 * std::cos(PI * x / HALF);
                t[phase][i] = (std::abs(x) < 1e-9 ? 1. : std::sin(PI * x) / (PI * x)) * window;
                sum += t[phase][i];
            }
            for (double& tap : t[phase])
                tap /= sum;
        }
        return t;
    }();
    double peak = 0.;
    const auto frames = ptrdiff_t(r.frames());
    for (ptrdiff_t at = 0; at < frames; ++at)
        for (const auto& phase : taps)
        {
            double sum = 0.;
            for (int i = 0; i < 2 * HALF; ++i)
                if (const ptrdiff_t from = at + i - HALF + 1; from >= 0 && from < frames)
                    sum += phase[i] * r.samples[size_t(from) * r.channels + channel];
            peak = std::max(peak, std::abs(sum));
        }
    return decibels(peak * peak);
}

void transform(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t size = 2; size <= n; size <<= 1)
    {
        const std::complex<double> turn = std::polar(1., -2. * PI / double(size));
        for (size_t first = 0; first < n; first += size)
        {
            std::complex<double> w = 1.;
            for (size_t k = 0; k < size / 2; ++k, w *= turn)
            {
                const auto even = a[first + k], odd = a[first + k + size / 2] * w;
                a[first + k] = even + odd;
                a[first + k + size / 2] = even - odd;
            }
        }
    }
}

void octaves(const Recording& r, unsigned channel, std::array<float, Channel::OCTAVES.size()>& to)
{
    constexpr size_t SIZE = 8192;
    std::array<double, Channel::OCTAVES.size()> power{};
    std::vector<std::complex<double>> window(SIZE);
    for (size_t first = 0; first < r.frames(); first += SIZE / 2)
    {
        for (size_t i = 0; i < SIZE; ++i)
        {
            const size_t at = first + i;
            const double shape = .5 - .5 * std::cos(2. * PI * double(i) / double(SIZE));
            window[i] = at < r.frames() ? r.samples[at * r.channels + channel] * shape : 0.;
        }
        transform(window);
        for (size_t bin = 1; bin < SIZE / 2; ++bin)
        {
            const double hz = double(bin) * r.rate / double(SIZE);
            const double octave = std::floor(std::log2(hz / Channel::OCTAVES[0]) + .5);
            if (octave >= 0. && octave < double(power.size()))
                power[size_t(octave)] += std::norm(window[bin]);
        }
    }
    // Two halves of the spectrum, and windows that overlap by a half: a sine keeps its level.
    const double whole = double(r.frames()) * double(SIZE);
    for (size_t i = 0; i < power.size(); ++i)
        to[i] = decibels(power[i] * 2. * (4. / 3.) / whole);
}

// A sound starts where the level of 5 ms is 12 dB above that of the 50 ms before it, and above -60 dB.
std::vector<double> onsets(const Recording& r)
{
    const size_t step = r.rate / 200;
    std::vector<double> power(r.frames() / step);
    for (size_t s = 0; s < power.size(); ++s)
        for (size_t i = s * step * r.channels, end = (s + 1) * step * r.channels; i < end; ++i)
            power[s] += double(r.samples[i]) * r.samples[i] / double(step);
    std::vector<double> times;
    for (size_t s = 0; s < power.size(); ++s)
    {
        double before = 1e-9;
        for (size_t k = s > 10 ? s - 10 : 0; k < s; ++k)
            before = std::max(before, power[k]);
        if (power[s] < 1e-6 || power[s] < before * 16.)
            continue;
        size_t first = s * step;
        const double floor = std::sqrt(before) * 2.;
        while (first + 1 < (s + 1) * step)
        {
            double peak = 0.;
            for (unsigned c = 0; c < r.channels; ++c)
                peak = std::max(peak, double(std::abs(r.samples[first * r.channels + c])));
            if (peak > floor)
                break;
            ++first;
        }
        if (times.empty() || double(first) / r.rate - times.back() > .05)
            times.push_back(double(first) / r.rate);
    }
    return times;
}

void print(std::string& to, const char* format, ...)
{
    char line[256];
    va_list values;
    va_start(values, format);
    vsnprintf(line, sizeof(line), format, values);
    va_end(values);
    to += line;
}
} // namespace

const std::vector<Speaker>& speakers(unsigned channels)
{
    using enum Speaker;
    static const std::vector<Speaker> mono{Center}, stereo{FrontLeft, FrontRight},
        quad{FrontLeft, FrontRight, BackLeft, BackRight},
        five{FrontLeft, FrontRight, Center, Bass, SideLeft, SideRight},
        seven{FrontLeft, FrontRight, Center, Bass, BackLeft, BackRight, SideLeft, SideRight};
    return channels == 1 ? mono : channels == 2 ? stereo : channels == 4 ? quad : channels == 6 ? five : seven;
}

const char* speaker_name(Speaker speaker)
{
    constexpr const char* names[] = {"front left", "front right", "centre", "bass", "back left", "back right",
        "side left", "side right"};
    return names[size_t(speaker)];
}

Measurement measure(const Recording& recording)
{
    Measurement m;
    const Loudness l = loudness(recording);
    m.loudness = l.whole;
    m.loudest = l.loudest;
    m.onsets = onsets(recording);
    m.channels.resize(recording.channels);
    for (unsigned c = 0; c < recording.channels; ++c)
    {
        Channel& channel = m.channels[c];
        channel.level = level(recording, 0., recording.seconds(), int(c));
        channel.true_peak = true_peak(recording, c);
        octaves(recording, c, channel.octaves);
        m.true_peak = std::max(m.true_peak, channel.true_peak);
    }
    return m;
}

float level(const Recording& r, double from, double to, int channel)
{
    const size_t first = std::min(size_t(std::max(from, 0.) * r.rate), r.frames());
    const size_t last = std::min(size_t(std::max(to, 0.) * r.rate), r.frames());
    double sum = 0.;
    for (size_t frame = first; frame < last; ++frame)
        for (unsigned c = 0; c < r.channels; ++c)
            if (channel < 0 || unsigned(channel) == c)
                sum += double(r.samples[frame * r.channels + c]) * r.samples[frame * r.channels + c];
    return last > first ? decibels(sum / double(last - first)) : SILENCE;
}

float pitch(const Recording& r, double from, double to, int channel)
{
    const size_t first = std::max<size_t>(size_t(std::max(from, 0.) * r.rate), 1);
    const size_t last = std::min(size_t(std::max(to, 0.) * r.rate), r.frames());
    const size_t c = size_t(std::max(channel, 0));
    size_t swings = 0, begun = 0, ended = 0;
    for (size_t frame = first; frame < last; ++frame)
        if (r.samples[(frame - 1) * r.channels + c] < 0.f && r.samples[frame * r.channels + c] >= 0.f)
        {
            begun = swings++ ? begun : frame;
            ended = frame;
        }
    return swings > 1 ? float(double(swings - 1) * r.rate / double(ended - begun)) : 0.f;
}

float largest_step(const Recording& r, double from, double to)
{
    const size_t first = std::max<size_t>(size_t(std::max(from, 0.) * r.rate), 1);
    const size_t last = std::min(size_t(std::max(to, 0.) * r.rate), r.frames());
    float step = 0.f;
    for (size_t i = first * r.channels; i < last * r.channels; ++i)
        step = std::max(step, std::abs(r.samples[i] - r.samples[i - r.channels]));
    return step;
}

std::string text(const Measurement& m, const Recording& recording)
{
    std::string out;
    print(out, "%u channels, %u Hz, %.2f s\n", recording.channels, recording.rate, recording.seconds());
    print(out, "loudness %.1f LUFS, the loudest 400 ms %.1f, true peak %.1f dB\n", m.loudness, m.loudest, m.true_peak);
    print(out, "starts at");
    for (const double time : m.onsets)
        print(out, " %.3f", time);
    print(out, "\n%-12s %6s %6s ", "", "level", "peak");
    for (const float hz : Channel::OCTAVES)
        print(out, hz < 1000 ? " %5.0f " : " %4.0fk ", hz < 1000 ? hz : hz / 1000);
    for (unsigned c = 0; c < recording.channels; ++c)
    {
        const Channel& channel = m.channels[c];
        print(out, "\n%-12s %6.1f %6.1f ", speaker_name(speakers(recording.channels)[c]), channel.level, channel.true_peak);
        for (const float octave : channel.octaves)
            print(out, " %5.0f ", octave);
    }
    return out + "\n";
}

bool write_wave(const std::string& path, const Recording& recording)
{
    // WAVE_FORMAT_EXTENSIBLE with the sub-format IEEE float.
    constexpr uint16_t EXTENSIBLE = 0xfffe;
    constexpr uint8_t SUBFORMAT[] = {3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
    constexpr uint32_t BITS[] = {1, 2, 4, 8, 16, 32, 512, 1024}; // of the speakers
    uint32_t mask = 0;
    for (const Speaker speaker : speakers(recording.channels))
        mask |= BITS[size_t(speaker)];

    std::vector<uint8_t> head;
    const auto put = [&head](auto value) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
        head.insert(head.end(), bytes, bytes + sizeof(value));
    };
    const auto name = [&head](const char* four) { head.insert(head.end(), four, four + 4); };
    const uint32_t size = uint32_t(recording.samples.size() * sizeof(float));
    const auto frame = uint16_t(recording.channels * sizeof(float));
    name("RIFF"), put(uint32_t(60 + size)), name("WAVE");
    name("fmt "), put(uint32_t(40)), put(EXTENSIBLE), put(uint16_t(recording.channels)), put(uint32_t(recording.rate));
    put(uint32_t(recording.rate * frame)), put(frame), put(uint16_t(32)), put(uint16_t(22)), put(uint16_t(32)), put(mask);
    head.insert(head.end(), std::begin(SUBFORMAT), std::end(SUBFORMAT));
    name("data"), put(size);

    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head.size()));
    file.write(reinterpret_cast<const char*>(recording.samples.data()), size);
    file.close();
    return bool(file);
}
} // namespace sound_check
