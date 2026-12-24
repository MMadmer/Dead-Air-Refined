// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundFeed.h"

#include "xrCore/Threading/ScopeLock.hpp"

#include <bit>
#include <chrono>

namespace
{
constexpr float MIDDLE = .7071f; // what is between two speakers, or behind them, in either (ITU-R BS.775)

// Of the speakers in the order of their bits. The low frequencies are left out: the other channels carry the sound
// without them.
constexpr std::array<std::array<float, SoundFeed::CHANNELS>, 11> SHARES{ {
    { 1.f, 0.f },
    { 0.f, 1.f },
    { MIDDLE, MIDDLE },
    { 0.f, 0.f },
    { MIDDLE, 0.f },
    { 0.f, MIDDLE },
    { 1.f, 0.f },
    { 0.f, 1.f },
    { .5f, .5f },
    { MIDDLE, 0.f },
    { 0.f, MIDDLE },
} };

u32 usual_speakers(u32 channels)
{
    constexpr std::array<u32, 9> BY_COUNT = { 0, 0x3, 0x3, 0x7, 0x33, 0x37, 0x3f, 0x70f, 0x63f };
    return BY_COUNT[std::min<size_t>(channels, BY_COUNT.size() - 1)];
}

// The device plays in steps and is asked at any time within one: where the sound was farthest ahead of the system's clock
// is where it stands. The two clocks differ by less than FEED_DRIFT, and what falls back farther than FEED_STEP has stood
// still.
constexpr double FEED_DRIFT = 2e-4;
constexpr double FEED_STEP = .1; // seconds

double system_seconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

SoundFeed::SoundFeed(u32 rate, u32 channels, u32 speakers)
    : m_rate(rate), m_channels(channels), m_size(rate), m_samples(size_t(rate) * CHANNELS)
{
    if (channels == 1)
    {
        m_shares[0] = { 1.f, 1.f };
        return;
    }
    if (std::popcount(speakers) < int(std::min(channels, SPEAKERS)))
        speakers = usual_speakers(channels);
    for (std::array<float, CHANNELS>& share : m_shares)
    {
        const u32 speaker = u32(std::countr_zero(speakers));
        if (speaker < SHARES.size())
            share = SHARES[speaker];
        speakers &= speakers - 1;
    }
}

u32 SoundFeed::ahead() const
{
    return u32(m_put.load(std::memory_order_acquire) - m_taken.load(std::memory_order_acquire));
}

u32 SoundFeed::room() const { return m_size - ahead(); }

void SoundFeed::put(const float* samples, u32 frames)
{
    const u64 first = m_put.load(std::memory_order_relaxed);
    const u32 heard = std::min(m_channels, SPEAKERS);
    for (u32 i = 0; i < frames; ++i)
    {
        float* to = &m_samples[size_t((first + i) % m_size) * CHANNELS];
        for (u32 side = 0; side < CHANNELS; ++side)
        {
            to[side] = 0.f;
            for (u32 channel = 0; samples && channel < heard; ++channel)
                to[side] += samples[size_t(i) * m_channels + channel] * m_shares[channel][side];
        }
    }
    m_put.store(first + frames, std::memory_order_release);
}

void SoundFeed::take(float* samples, u32 frames)
{
    const u64 first = m_taken.load(std::memory_order_relaxed);
    for (u32 done = 0; done < frames;)
    {
        const u32 at = u32((first + done) % m_size);
        const u32 count = std::min(frames - done, m_size - at);
        std::copy_n(&m_samples[size_t(at) * CHANNELS], size_t(count) * CHANNELS, samples + size_t(done) * CHANNELS);
        done += count;
    }
    m_taken.store(first + frames, std::memory_order_release);
}

void SoundFeed::tell(double behind, bool goes)
{
    const double now = system_seconds();
    const double lead = double(m_taken.load(std::memory_order_relaxed)) / m_rate - behind - now;
    ScopeLock lock(&m_lock);
    m_lead -= FEED_DRIFT * (now - m_told);
    if (!goes || lead > m_lead || lead < m_lead - FEED_STEP)
        m_lead = lead;
    m_told = now;
    m_goes = goes;
}

double SoundFeed::heard() const
{
    ScopeLock lock(&m_lock);
    // A mixer that is busy with its device tells nothing for a while, and nothing is heard.
    const double now = m_goes ? std::min(system_seconds(), m_told + FEED_STEP) : m_told;
    return std::max(now + m_lead, 0.);
}
