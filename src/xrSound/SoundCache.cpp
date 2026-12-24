// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundCache.h"
#include "SoundFile.h"
#include "SoundRender_Source.h"

namespace
{
constexpr float SEAM = .01f; // of the full scale: a smaller step where a loop begins again is not heard

// Sixteen bits hide their steps behind a noise of one step (a triangular dither): half the memory of floats, and what
// is left of the error is a hiss at -93 dB instead of a rasp on every tail.
void to_16_bits(std::span<const float> from, s16* to)
{
    u32 state = 0x9e3779b9u;
    const auto random = [&state] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    for (const float sample : from)
        *to++ = s16(std::clamp(std::floor(sample * 32767.f + random() - random() + .5f), -32768.f, 32767.f));
}

void measure(std::span<const float> samples, const SoundHeader& header, SoundSample& sample)
{
    constexpr size_t TENTH = 5; // slices

    SoundLevels meter;
    meter.start(header.rate, header.channels);
    sample.levels.resize(size_t(double(header.frames) / header.rate / SoundLevels::SLICE) + 1);
    meter.measure(samples, sample.levels);
    float energy = 0.f;
    sample.loudest = 0.f;
    for (size_t i = 0; i < sample.levels.size(); ++i)
    {
        energy += sample.levels[i].energy - (i >= TENTH ? sample.levels[i - TENTH].energy : 0.f);
        sample.loudest = std::max(sample.loudest, energy / TENTH);
    }
    float highest = 1.f;
    for (const float value : samples)
        highest = std::max(highest, std::abs(value));
    sample.scale = highest;
}
} // namespace

bool SoundCache::takes(const CSoundRender_Source& source, bool looped, bool shared)
{
    if (shared && source.length_sec() <= LONGEST_SHARED)
        return true;
    if (source.length_sec() > LONGEST)
        return false;
    const SoundFindings* found = source.findings();
    return !looped || (found && found->ends <= SEAM);
}

void SoundCache::acquire(CSoundRender_Source& source)
{
    SoundSample& sample = source.sample;
    sample.used = m_tick;
    ++sample.voices;

    if (sample.state.load(std::memory_order_relaxed) != SoundSample::Absent)
    {
        ++m_hits;
        return;
    }
    ++m_misses;
    sample.state.store(SoundSample::Decoding, std::memory_order_relaxed);
    m_listed.push_back(&source);
    sample.job.start(JobPriority::High, "sound: decode", [this, &source] { decode(source); });
}

void SoundCache::release(CSoundRender_Source& source)
{
    VERIFY(source.sample.voices);
    --source.sample.voices;
}

bool SoundCache::examine(CSoundRender_Source& source)
{
    if (source.findings())
        return true;
    if (source.examination.busy())
        return false;
    if (std::ranges::find(m_examinations, &source.examination) == m_examinations.end())
        m_examinations.push_back(&source.examination);
    source.examination.start(JobPriority::High, "sound: examine", [this, &source] {
        SoundFile file;
        source.learn(file.open(source.path()) ? SoundFindings::of(file, source.asked_cut()) : SoundFindings());
        m_decoded.raise();
    });
    return source.findings();
}

void SoundCache::decode(CSoundRender_Source& source)
{
    const u32 frames = source.header().frames, rate = source.header().rate, channels = source.header().channels;
    SoundSample& sample = source.sample;
    xr_vector<float> samples(size_t(frames) * channels);
    SoundFile file;
    bool read = file.open(source.path());
    if (read)
    {
        const SoundFindings* known = source.findings();
        SoundFindings found;
        found.cut = known ? known->cut : broken_ends(file).with(source.asked_cut());
        file.cut(found.cut);
        file.seek(0);
        read = file.read(samples.data(), frames);
        // What it begins and ends with is a step out of silence and into it.
        std::array<float, SoundFile::MAX_CHANNELS> first{}, last{};
        std::copy_n(samples.begin(), channels, first.begin());
        std::copy_n(samples.end() - channels, channels, last.begin());
        SoundEdge::take_from_start(samples, channels, first.data());
        SoundEdge::take_from_end(samples, channels, last.data());
        measure(samples, source.header(), sample);
        if (read && !known)
        {
            const SoundCut cut = found.cut;
            found = SoundFindings::of(samples, rate, channels, sample.levels);
            for (const auto& end : { first, last })
                for (const float value : end)
                    found.ends = std::max(found.ends, std::abs(value));
            found.cut = cut;
            found.asked = source.asked_cut();
            source.learn(found);
        }
    }
    if (read)
    {
        if (sample.scale > 1.f)
            for (float& value : samples)
                value /= sample.scale;
        sample.samples.resize(samples.size());
        to_16_bits(samples, sample.samples.data());
        sample.bytes = u32(samples.size() * sizeof(s16));
        m_bytes.fetch_add(sample.bytes, std::memory_order_relaxed);
    }
    sample.state.store(read ? SoundSample::Decoded : SoundSample::Failed, std::memory_order_release);
    m_decoded.raise();
}

SoundSample::State SoundCache::state(CSoundRender_Source& source)
{
    SoundSample& sample = source.sample;
    const auto state = SoundSample::State(sample.state.load(std::memory_order_acquire));
    if (state != SoundSample::Decoded)
        return state;
    alGenBuffers(1, &sample.buffer);
    alBufferData(sample.buffer, source.header().channels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16,
        sample.samples.data(), ALsizei(sample.bytes), ALsizei(source.header().rate));
    sample.samples = {};
    sample.state.store(SoundSample::Ready, std::memory_order_relaxed);
    return SoundSample::Ready;
}

void SoundCache::update(u64 budget)
{
    ++m_tick;
    // The oldest go until a tenth of the budget is free, not one at every update.
    u64 bytes = m_bytes.load(std::memory_order_relaxed);
    if (bytes <= budget)
        return;
    std::ranges::sort(m_listed, std::ranges::greater(), [](const CSoundRender_Source* source) { return source->sample.used; });
    for (size_t i = m_listed.size(); i-- && bytes > budget / 10 * 9;)
    {
        CSoundRender_Source& source = *m_listed[i];
        if (source.sample.voices || source.sample.job.busy())
            continue;
        bytes -= source.sample.bytes;
        ++m_evicted;
        forget(source);
        m_listed.erase(m_listed.begin() + i);
    }
}

void SoundCache::forget(CSoundRender_Source& source)
{
    SoundSample& sample = source.sample;
    if (sample.buffer)
        alDeleteBuffers(1, &sample.buffer);
    m_bytes.fetch_sub(sample.bytes, std::memory_order_relaxed);
    sample.samples = {};
    sample.levels = {};
    sample.buffer = 0;
    sample.bytes = 0;
    sample.state.store(SoundSample::Absent, std::memory_order_release);
}

void SoundCache::clear()
{
    for (const SoundJob* examination : m_examinations)
        examination->wait();
    m_examinations.clear();
    for (CSoundRender_Source* source : m_listed)
    {
        source->sample.job.wait();
        forget(*source);
    }
    m_listed.clear();
}

SoundCache::Counters SoundCache::counters() const
{
    return { m_hits, m_misses, m_evicted, u32(m_listed.size()), m_bytes.load(std::memory_order_relaxed) };
}
