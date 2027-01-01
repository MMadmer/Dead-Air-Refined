// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"
#include "SoundStream.h"

#include "xrCore/Tuning.h"

#include <functional>

namespace
{
// configs\engine\sound_recordings.ltx
struct SoundJointsData
{
    float step, steeper, let_go;
    u32 around; // frames

    void Read(const Tuning::Section& in)
    {
        in(step, "step");
        in(steeper, "steeper");
        in(around, "around", 1, 65536);
        in(let_go, "let_go", 0.f, 1.f);
    }
};
const Tuning::Table<SoundJointsData> g_sound_joints{"engine_sound_joints"};
} // namespace

void SoundStream::open(ALuint source, const SoundChain& chain, double from, bool looped)
{
    begin(source, chain.parts[0]->header().rate, chain.parts[0]->header().channels);
    m_chain = chain;
    m_looped = looped;
    seek(from);
}

void SoundStream::open(ALuint source, SoundFeed& feed)
{
    begin(source, feed.rate(), SoundFeed::CHANNELS);
    m_feed = &feed;
}

void SoundStream::begin(ALuint source, u32 rate, u32 channels)
{
    m_source = source;
    A_CHK(alGenBuffers(BLOCKS, m_buffers.data()));
    m_over = false;
    m_rate = rate;
    m_channels = channels;
    m_meter.start(m_rate, m_channels);
    m_joint = Joint::Start;
    m_last = m_steepest = m_step = {};
    m_step_at = m_behind = 0;
}

void SoundStream::close()
{
    A_CHK(alDeleteBuffers(BLOCKS, m_buffers.data()));
    m_file.close();
    m_feed = nullptr;
    m_first = m_queued = 0;
    m_over = true;
}

void SoundStream::seek(double to)
{
    for (m_part = 0; m_part + 1 < m_chain.count; ++m_part)
    {
        const double part = m_chain.parts[m_part]->seconds();
        if (to < part)
            break;
        to -= part;
    }
    m_frame = std::floor(to * m_chain.parts[m_part]->header().rate);
}

double SoundStream::queued_seconds() const
{
    u32 frames = 0;
    for (u32 i = 0; i < m_queued; ++i)
        frames += m_frames[(m_first + i) % BLOCKS];
    return double(frames - std::min(frames, m_behind)) / m_rate;
}

SoundLevel SoundStream::next_level(float seconds) const
{
    SoundLevel loudest;
    ALint offset = 0; // in the queue
    alGetSourcei(m_source, AL_SAMPLE_OFFSET, &offset);
    float from = float(offset), left = seconds * float(m_rate);
    for (u32 i = 0; i < m_queued && left > 0.f; ++i)
    {
        const u32 block = (m_first + i) % BLOCKS;
        const float frames = float(m_frames[block]);
        if (from >= frames)
        {
            from -= frames;
            continue;
        }
        loudest.take_louder(level_ahead(m_levels[block], from / frames, left / frames, false));
        left -= frames - from;
        from = 0.f;
    }
    return loudest;
}

float SoundStream::loudest() const
{
    float loudest = 0.f;
    for (u32 i = 0; i < m_queued; ++i)
    {
        float energy = 0.f;
        for (const SoundLevel& slice : m_levels[(m_first + i) % BLOCKS])
            energy += slice.energy;
        loudest = std::max(loudest, energy / SLICES);
    }
    return loudest;
}

void SoundStream::unqueue(u32 count)
{
    std::array<ALuint, BLOCKS> heard;
    A_CHK(alSourceUnqueueBuffers(m_source, ALsizei(count), heard.data()));
    m_first = (m_first + count) % BLOCKS;
    m_queued -= count;
}

void SoundStream::update()
{
    ALint processed = 0;
    alGetSourcei(m_source, AL_BUFFERS_PROCESSED, &processed);
    if (processed)
        unqueue(u32(processed));
}

bool SoundStream::feed()
{
    if (!wants())
        return false;
    const u32 frames = decode_block();
    if (!frames)
        return false;
    const u32 last = (m_first + m_queued) % BLOCKS;
    A_CHK(alBufferData(m_buffers[last], m_channels == 1 ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32,
        m_block.data(), ALsizei(frames * m_channels * sizeof(float)), ALsizei(m_rate)));
    A_CHK(alSourceQueueBuffers(m_source, 1, &m_buffers[last]));
    m_meter.measure({ m_block.data(), size_t(frames) * m_channels }, m_levels[last]);
    m_frames[last] = frames;
    ++m_queued;

    // A source that stopped starts from the front of its queue: what has been heard goes first.
    ALint state = AL_INITIAL;
    alGetSourcei(m_source, AL_SOURCE_STATE, &state);
    if (state == AL_STOPPED)
    {
        if (m_queued > 1)
            unqueue(m_queued - 1);
        alSourcePlay(m_source);
    }
    return true;
}

// The next block of the chain, across its parts and, looped, over its end. The last one is longer by the step it ends
// with.
u32 SoundStream::decode_block()
{
    const u32 wanted = u32(m_rate * BLOCK);
    m_block.resize(size_t(wanted + SoundEdge::FRAMES) * m_channels);
    u32 done = 0;
    while (done < wanted)
    {
        const u32 got = decode_part(m_block.data() + size_t(done) * m_channels, wanted - done);
        if (got)
        {
            if (m_joint != Joint::None)
                join(done, got);
            let_go(done, got);
            done += got;
            continue;
        }
        m_frame = 0.;
        m_joint = Joint::Seam;
        if (++m_part < m_chain.count)
            continue;
        m_part = 0;
        if (!m_looped)
        {
            m_over = true;
            break;
        }
    }
    remember(done);
    if (!m_over)
        return done;

    const auto behind = std::span(m_block).subspan(size_t(done) * m_channels, size_t(SoundEdge::FRAMES) * m_channels);
    std::ranges::fill(behind, 0.f);
    Frame step;
    std::ranges::transform(m_last, step.begin(), std::negate<>());
    SoundEdge::take_from_start(behind, m_channels, step.data());
    m_behind = SoundEdge::FRAMES;
    return done + m_behind;
}

// What begins at a frame of the block begins from silence, or from where the wave has been before it.
void SoundStream::join(u32 at, u32 frames)
{
    const std::span block = std::span(m_block).first(size_t(at + frames) * m_channels);
    const Joint joint = std::exchange(m_joint, Joint::None);
    if (joint == Joint::Start)
    {
        Frame first{};
        std::copy_n(block.begin() + size_t(at) * m_channels, m_channels, first.begin());
        SoundEdge::take_from_start(block.subspan(size_t(at) * m_channels), m_channels, first.data());
        return;
    }
    const SoundJointsData& joints = *g_sound_joints;
    remember(at);
    m_step_at = 0;
    for (u32 channel = 0; channel < m_channels; ++channel)
    {
        const auto sample = [&](u32 frame) { return block[size_t(frame) * m_channels + channel]; };
        float steepest = m_steepest[channel];
        for (u32 frame = at + 1; frame < std::min(at + joints.around, at + frames); ++frame)
            steepest = std::max(steepest, std::abs(sample(frame) - sample(frame - 1)));
        const float step = sample(at) - m_last[channel];
        m_step[channel] = std::abs(step) > std::max(joints.step, steepest * joints.steeper) ? step : 0.f;
    }
}

// The step at the last joint is taken from what comes after it, less and less.
void SoundStream::let_go(u32 at, u32 frames)
{
    const u32 whole = u32(g_sound_joints->let_go * m_rate);
    const u32 count = m_step != Frame() ? std::min(frames, whole - m_step_at) : 0;
    for (u32 i = 0; i < count; ++i, ++m_step_at)
        for (u32 channel = 0; channel < m_channels; ++channel)
            m_block[size_t(at + i) * m_channels + channel] -=
                m_step[channel] * (.5f + .5f * std::cos(PI * float(m_step_at) / float(whole)));
    if (m_step_at == whole)
        m_step = {};
}

// How the wave has come to the end of the first `frames` of the block.
void SoundStream::remember(u32 frames)
{
    if (!frames)
        return;
    const u32 around = g_sound_joints->around;
    for (u32 channel = 0; channel < m_channels; ++channel)
    {
        const auto sample = [&](u32 frame) { return m_block[size_t(frame) * m_channels + channel]; };
        m_steepest[channel] = 0.f;
        for (u32 frame = frames > around ? frames - around : 1; frame < frames; ++frame)
            m_steepest[channel] = std::max(m_steepest[channel], std::abs(sample(frame) - sample(frame - 1)));
        m_last[channel] = sample(frames - 1);
    }
}

// Up to `frames` of the part it is in, 0 at its end. A tail may differ from the sound it follows in its rate and
// channels, and one queue takes only one of each.
u32 SoundStream::decode_part(float* to, u32 frames)
{
    if (m_feed)
    {
        m_feed->take(to, frames);
        return frames;
    }
    const SoundHeader& part = m_chain.parts[m_part]->header();
    if (!m_file.is_open() || m_file_part != m_part)
    {
        m_file.open(m_chain.parts[m_part]->path());
        m_file_part = m_part;
        if (const SoundFindings* found = m_chain.parts[m_part]->findings())
            m_file.cut(found->cut);
    }
    const auto read = [this, &part](float* samples, u32 first, u32 count) {
        u32 got = 0;
        if (m_file.is_open())
        {
            m_file.seek(first);
            got = m_file.read(samples, count);
        }
        std::fill(samples + size_t(got) * part.channels, samples + size_t(count) * part.channels, 0.f);
    };

    const double step = double(part.rate) / m_rate;
    const double left = std::ceil((part.frames - m_frame) / step);
    if (left < 1.)
        return 0;
    frames = u32(std::min(double(frames), left));
    const u32 first = u32(m_frame);
    if (part.rate == m_rate && part.channels == m_channels)
    {
        read(to, first, frames);
        m_frame += frames;
        return frames;
    }

    const u32 needed = std::min(part.frames - first, u32(m_frame - first + (frames - 1) * step) + 2);
    m_decoded.resize(size_t(needed) * part.channels);
    read(m_decoded.data(), first, needed);
    const auto sample = [this, &part](u32 frame, u32 channel) {
        const float* at = m_decoded.data() + size_t(frame) * part.channels;
        if (part.channels == m_channels)
            return at[channel];
        return part.channels == 1 ? at[0] : (at[0] + at[1]) * .5f;
    };
    for (u32 i = 0; i < frames; ++i)
    {
        const double at = m_frame - first + i * step;
        const u32 before = std::min(u32(at), needed - 1);
        const u32 after = std::min(before + 1, needed - 1);
        const float share = float(at - before);
        for (u32 channel = 0; channel < m_channels; ++channel)
            *to++ = sample(before, channel) + (sample(after, channel) - sample(before, channel)) * share;
    }
    m_frame += frames * step;
    return frames;
}
