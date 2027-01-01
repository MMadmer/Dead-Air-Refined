// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundCache.h"
#include "SoundFile.h"
#include "SoundRender_Source.h"

#include "xrCore/Tuning.h"

#include <array>
#include <emmintrin.h>

namespace
{
// configs\engine\sound_recordings.ltx
struct SoundSamplesData
{
    float longest, longest_shared, loop_step;

    void Read(const Tuning::Section& in)
    {
        in(longest, "longest");
        in(longest_shared, "longest_shared");
        in(loop_step, "loop_step");
    }
};
const Tuning::Table<SoundSamplesData> g_sound_samples{"engine_sound_samples"};

// Sixteen bits hide their steps behind a noise of one step (a triangular dither): half the memory of floats, and what
// is left of the error is a hiss at -93 dB instead of a rasp on every tail. Any noise will do: a sample comes out within
// a step and a half of itself.
void to_16_bits(std::span<const float> from, s16* to)
{
    __m128i state = _mm_setr_epi32(int(0x9e3779b9u), 0x3c6ef372, int(0xdaa66d2bu), 0x78dde6e4);
    const auto random = [&state] {
        state = _mm_xor_si128(state, _mm_slli_epi32(state, 13));
        state = _mm_xor_si128(state, _mm_srli_epi32(state, 17));
        state = _mm_xor_si128(state, _mm_slli_epi32(state, 5));
        return _mm_mul_ps(_mm_cvtepi32_ps(_mm_srli_epi32(state, 8)), _mm_set1_ps(1.f / 16777216.f));
    };
    // Four samples; what is louder than the scale is as loud as it, and what is no number is silence.
    const auto pack = [&](const float* samples) {
        const __m128 noise = _mm_sub_ps(random(), random());
        const __m128 value = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(samples), _mm_set1_ps(32767.f)), noise);
        const __m128 number = _mm_and_ps(value, _mm_cmpord_ps(value, value));
        const __m128i whole = _mm_cvtps_epi32(_mm_min_ps(number, _mm_set1_ps(32767.f)));
        return _mm_packs_epi32(whole, whole);
    };
    size_t i = 0;
    for (; i + 4 <= from.size(); i += 4)
        _mm_storel_epi64(reinterpret_cast<__m128i*>(to + i), pack(from.data() + i));
    if (const size_t left = from.size() - i)
    {
        std::array<float, 4> last{};
        std::ranges::copy(from.last(left), last.begin());
        std::array<s16, 8> packed;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(packed.data()), pack(last.data()));
        std::copy_n(packed.begin(), left, to + i);
    }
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

float SoundCache::longest() { return g_sound_samples->longest; }

bool SoundCache::takes(const CSoundRender_Source& source, bool looped, bool shared)
{
    if (shared && source.length_sec() <= g_sound_samples->longest_shared)
        return true;
    if (source.length_sec() > longest())
        return false;
    const SoundFindings* found = source.findings();
    return !looped || (found && found->ends <= g_sound_samples->loop_step);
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
