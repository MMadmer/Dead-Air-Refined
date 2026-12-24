// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundFindings.h"

namespace
{
constexpr u32 MOMENT = 20;            // slices, 400 ms: the ear tells how loud something is by no less
constexpr float QUIET_SHARE = .01f;   // of the loudest moment's energy: a quieter one is a pause
constexpr float USUAL = .95f;         // of the moments are no louder
constexpr float WHOLE = 60.f;         // seconds; a longer recording is looked at in
constexpr u32 PLACES = 24;            // places
constexpr float PLACE = .5f;          // of so many seconds, of which the meter needs the first tenth to settle

constexpr u32 AT_THE_END = 256, BESIDE = 2048; // frames
constexpr float NOTHING_LIKE = 4.f; // times the wave beside it

// How loud it is where it is loud: `moments` are the energies of its moments.
float usual_loudness(xr_vector<float>& moments)
{
    if (moments.empty())
        return SoundFindings().loudness;
    const float quiet = *std::ranges::max_element(moments) * QUIET_SHARE;
    std::erase_if(moments, [quiet](float energy) { return energy < quiet; });
    if (moments.empty())
        return SoundFindings().loudness;
    const auto usual = moments.begin() + ptrdiff_t(USUAL * float(moments.size() - 1) + .5f);
    std::ranges::nth_element(moments, usual);
    return energy_to_loudness(*usual);
}

float highest_of(std::span<const float> samples)
{
    float highest = 0.f;
    for (const float sample : samples)
        highest = std::max(highest, std::abs(sample));
    return highest;
}

// From the whole of a step to nothing of it, without a corner at either end.
float left_of_step(size_t frame)
{
    return .5f + .5f * std::cos(PI * float(frame) / float(SoundEdge::FRAMES));
}
} // namespace

SoundFindings SoundFindings::of(
    std::span<const float> samples, u32 rate, u32 channels, std::span<const SoundLevel> levels)
{
    SoundFindings found;
    if (samples.size() < channels || levels.empty())
        return found;
    found.peak = highest_of(samples);
    found.ends = std::max(highest_of(samples.first(channels)), highest_of(samples.last(channels)));

    // With silence before and after it: a blow at its very beginning or end is as loud as one in its middle, and one shorter
    // than a moment has a loudness too.
    const float slice = float(samples.size() / channels) / (float(rate) * SoundLevels::SLICE * float(levels.size()));
    xr_vector<float> moments;
    moments.reserve(levels.size() + MOMENT);
    float energy = 0.f;
    for (size_t i = 0; i + 1 < levels.size() + MOMENT; ++i)
    {
        if (i < levels.size())
            energy += levels[i].energy;
        if (i >= MOMENT)
            energy -= levels[i - MOMENT].energy;
        moments.push_back(std::max(energy, 0.f) * slice / MOMENT);
    }
    found.loudness = usual_loudness(moments);
    return found;
}

SoundFindings SoundFindings::of(SoundFile& file, const SoundCut& asked)
{
    const SoundCut cut = broken_ends(file).with(asked);
    file.cut(cut);

    const u32 rate = file.rate(), channels = file.channels();
    SoundFindings found;
    SoundLevels meter;
    xr_vector<float> samples;
    xr_vector<SoundLevel> levels;
    const auto look = [&](u32 from, u32 frames) {
        samples.resize(size_t(frames) * channels);
        file.seek(from);
        samples.resize(size_t(file.read(samples.data(), frames)) * channels);
        levels.resize(size_t(double(frames) / rate / SoundLevels::SLICE) + 1);
        meter.start(rate, channels);
        meter.measure(samples, levels);
        return of(samples, rate, channels, levels);
    };
    if (file.frames() <= u32(WHOLE * float(rate)))
        found = look(0, file.frames());
    else
    {
        const u32 frames = u32(PLACE * float(rate));
        xr_vector<float> moments;
        for (u32 i = 0; i < PLACES; ++i)
        {
            const SoundFindings here = look(u32(u64(file.frames() - frames) * i / (PLACES - 1)), frames);
            found.peak = std::max(found.peak, here.peak);
            if (samples.empty())
                continue;
            if (!i)
                found.ends = highest_of(std::span(samples).first(channels));
            else if (i + 1 == PLACES)
                found.ends = std::max(found.ends, highest_of(std::span(samples).last(channels)));
            float energy = 0.f;
            for (const SoundLevel& level : std::span(levels).last(MOMENT))
                energy += level.energy;
            moments.push_back(energy / MOMENT);
        }
        found.loudness = usual_loudness(moments);
    }
    found.cut = cut;
    found.asked = asked;
    return found;
}

SoundCut broken_ends(SoundFile& file)
{
    if (file.frames() <= AT_THE_END + BESIDE)
        return {};
    const u32 channels = file.channels();
    xr_vector<float> samples(size_t(AT_THE_END + BESIDE) * channels);

    // How many frames of an end are broken, `frame` telling them from the very end on.
    const auto broken = [&](u32 from, auto&& frame) -> u16 {
        file.seek(from);
        if (file.read(samples.data(), AT_THE_END + BESIDE) != AT_THE_END + BESIDE)
            return 0;
        const auto peak = [&](u32 index) {
            return highest_of(std::span(samples).subspan(size_t(frame(index)) * channels, channels));
        };
        float end = 0.f, beside = 0.f;
        for (u32 i = 0; i < AT_THE_END + BESIDE; ++i)
        {
            float& highest = i < AT_THE_END ? end : beside;
            highest = std::max(highest, peak(i));
        }
        if (end <= 1.f || end <= beside * NOTHING_LIKE)
            return 0;
        const float usual = std::min(beside * 2.f, 1.f);
        u32 last = AT_THE_END;
        while (last && peak(last - 1) <= usual)
            --last;
        return u16(last);
    };
    SoundCut cut;
    cut.head = broken(0, [](u32 index) { return index; });
    cut.tail = broken(file.frames() - AT_THE_END - BESIDE, [](u32 index) { return AT_THE_END + BESIDE - 1 - index; });
    return cut;
}

void SoundEdge::take_from_start(std::span<float> samples, u32 channels, const float* step)
{
    const size_t frames = std::min(samples.size() / channels, size_t(FRAMES));
    for (size_t frame = 0; frame < frames; ++frame)
        for (u32 channel = 0; channel < channels; ++channel)
            samples[frame * channels + channel] -= step[channel] * left_of_step(frame);
}

void SoundEdge::take_from_end(std::span<float> samples, u32 channels, const float* step)
{
    const size_t whole = samples.size() / channels, frames = std::min(whole, size_t(FRAMES));
    for (size_t frame = 0; frame < frames; ++frame)
        for (u32 channel = 0; channel < channels; ++channel)
            samples[(whole - 1 - frame) * channels + channel] -= step[channel] * left_of_step(frame);
}
