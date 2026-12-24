// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"
#include "SoundStream.h"

void SoundStream::open(ALuint source, const SoundChain& chain, double from, bool looped)
{
    m_source = source;
    A_CHK(alGenBuffers(BLOCKS, m_buffers.data()));
    m_chain = chain;
    m_looped = looped;
    m_over = false;
    m_rate = chain.parts[0]->header().rate;
    m_channels = chain.parts[0]->header().channels;
    m_meter.start(m_rate, m_channels);
    seek(from);
}

void SoundStream::close()
{
    A_CHK(alDeleteBuffers(BLOCKS, m_buffers.data()));
    m_file.close();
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
    return double(frames) / m_rate;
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

// The next block of the chain, across its parts and, looped, over its end.
u32 SoundStream::decode_block()
{
    const u32 wanted = u32(m_rate * BLOCK);
    m_block.resize(size_t(wanted) * m_channels);
    u32 done = 0;
    while (done < wanted)
    {
        const u32 got = decode_part(m_block.data() + size_t(done) * m_channels, wanted - done);
        done += got;
        if (got)
            continue;
        m_frame = 0.;
        if (++m_part < m_chain.count)
            continue;
        m_part = 0;
        if (!m_looped)
        {
            m_over = true;
            break;
        }
    }
    return done;
}

// Up to `frames` of the part it is in, 0 at its end. A tail may differ from the sound it follows in its rate and
// channels, and one queue takes only one of each.
u32 SoundStream::decode_part(float* to, u32 frames)
{
    const SoundHeader& part = m_chain.parts[m_part]->header();
    if (!m_file.is_open() || m_file_part != m_part)
    {
        m_file.open(m_chain.parts[m_part]->path());
        m_file_part = m_part;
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
