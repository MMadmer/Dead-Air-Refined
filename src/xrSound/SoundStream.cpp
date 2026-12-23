// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"
#include "SoundRender_Source.h"
#include "SoundStream.h"

#include "xrCore/Threading/ScopeLock.hpp"

namespace
{
double seconds_of(const CSoundRender_Source& source) { return double(source.header().frames) / source.header().rate; }
} // namespace

void SoundChain::add(CSoundRender_Source* source)
{
    if (source && count < MAX_PARTS)
        parts[count++] = source;
}

double SoundChain::length() const
{
    double seconds = 0.;
    for (u32 i = 0; i < count; ++i)
        seconds += seconds_of(*parts[i]);
    return seconds;
}

void SoundStream::create(ALuint source)
{
    m_source = source;
    alGenBuffers(BLOCKS, m_buffers.data());
}

void SoundStream::destroy()
{
    stop();
    m_job.wait();
    alSourcei(m_source, AL_BUFFER, 0);
    alDeleteBuffers(BLOCKS, m_buffers.data());
}

void SoundStream::start(const SoundChain& chain, double from, bool looped)
{
    VERIFY(!busy());
    // What an earlier sound left in the queue.
    alSourceRewind(m_source);
    alSourcei(m_source, AL_BUFFER, 0);
    m_free = m_buffers;
    m_free_count = BLOCKS;

    m_file.close();
    m_chain = chain;
    m_looped = looped;
    m_ended = false;
    m_rate = chain.parts[0]->header().rate;
    m_channels = chain.parts[0]->header().channels;
    m_cancelled = false;
    m_resumed = -1.;
    seek(from);
    m_job.start([this] { fill(); });
}

void SoundStream::stop()
{
    ScopeLock lock(&m_lock);
    m_cancelled = true;
    alSourceRewind(m_source);
}

void SoundStream::tidy()
{
    if (m_cancelled && !busy())
        m_file.close();
}

void SoundStream::settle()
{
    m_job.wait();
    tidy();
}

void SoundStream::update()
{
    if (busy() || m_ended)
        return;
    ALint processed = 0;
    alGetSourcei(m_source, AL_BUFFERS_PROCESSED, &processed);
    if (processed)
        m_job.start([this] { fill(); });
}

bool SoundStream::take_resumed(double& at)
{
    const double resumed = m_resumed.exchange(-1.);
    if (resumed < 0.)
        return false;
    at = resumed;
    return true;
}

double SoundStream::place() const
{
    double seconds = m_frame / m_chain.parts[m_part]->header().rate;
    for (u32 i = 0; i < m_part; ++i)
        seconds += seconds_of(*m_chain.parts[i]);
    return seconds;
}

void SoundStream::seek(double to)
{
    for (m_part = 0; m_part + 1 < m_chain.count; ++m_part)
    {
        const double part = seconds_of(*m_chain.parts[m_part]);
        if (to < part)
            break;
        to -= part;
    }
    m_frame = std::floor(to * m_chain.parts[m_part]->header().rate);
}

void SoundStream::unqueue(ALint count)
{
    if (count <= 0)
        return;
    alSourceUnqueueBuffers(m_source, count, m_free.data() + m_free_count);
    m_free_count += count;
}

void SoundStream::fill()
{
    while (!m_cancelled.load(std::memory_order_acquire) && !m_ended)
    {
        if (!m_free_count)
        {
            ALint processed = 0;
            alGetSourcei(m_source, AL_BUFFERS_PROCESSED, &processed);
            unqueue(processed);
            if (!m_free_count)
                return;
        }

        const double from = place();
        const u32 frames = decode_block();
        if (!frames)
            return;
        const ALuint buffer = m_free[--m_free_count];
        alBufferData(buffer, m_channels == 1 ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32, m_block.data(),
            ALsizei(frames * m_channels * sizeof(float)), ALsizei(m_rate));
        queue(buffer, from);
    }
}

void SoundStream::queue(ALuint buffer, double from)
{
    ScopeLock lock(&m_lock);
    if (m_cancelled.load(std::memory_order_relaxed))
        return;
    alSourceQueueBuffers(m_source, 1, &buffer);
    ALint state = 0;
    alGetSourcei(m_source, AL_SOURCE_STATE, &state);
    if (state == AL_PLAYING)
        return;
    // A source that stopped starts from the front of its queue: what has been heard goes first.
    if (state == AL_STOPPED)
    {
        ALint queued = 0;
        alGetSourcei(m_source, AL_BUFFERS_QUEUED, &queued);
        unqueue(queued - 1);
        m_resumed = from;
    }
    alSourcePlay(m_source);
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
            m_ended = true;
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
