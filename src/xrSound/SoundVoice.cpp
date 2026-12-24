// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundCache.h"
#include "SoundDevice.h"
#include "SoundRender_Effects.h"
#include "SoundVoice.h"

namespace
{
// Of AL_SOFTX_source_panning, which the library's headers leave out.
constexpr ALenum PANNING_ENABLED = 0x19EC;
constexpr ALenum PAN = 0x19ED;

// How much louder than from the side the mixer's own stereo plays what is straight ahead, in either speaker.
constexpr float AHEAD = .0957f;

constexpr double HALFWAY = .02; // seconds into a sound from which on its beginning is no beginning any more
constexpr float SLOWEST = EPS_L, FASTEST = 100.f;
} // namespace

bool SoundVoice::create()
{
    alGetError();
    alGenSources(1, &m_source);
    if (alGetError() != AL_NO_ERROR)
        return false;
    m_pans = alIsExtensionPresent("AL_SOFTX_source_panning");
    return true;
}

void SoundVoice::destroy()
{
    cut();
    alDeleteSources(1, &m_source);
}

void SoundVoice::start(const SoundVoiceState& state, ALint64SOFT due)
{
    m_state = state;
    m_begins = state.begins;
    m_due = due;
    m_fade = state.from > HALFWAY ? 0.f : 1.f;
    m_fade_time = FADE;
    m_stood = 0.f;
    if (state.chain.count == 1 && !state.streamed && SoundCache::takes(*state.chain.parts[0]))
        m_cache.acquire(*(m_sampled = state.chain.parts[0]));
    else
    {
        m_streamed = true;
        m_stream.open(m_source, state.chain, state.from, state.looped);
    }
}

void SoundVoice::leave(float seconds)
{
    m_leaving = true;
    m_fade_time = seconds;
}

void SoundVoice::finish()
{
    m_finishing = true;
    m_state.held = false;
}

void SoundVoice::cut()
{
    alSourceRewind(m_source);
    alSourcei(m_source, AL_BUFFER, 0);
    if (m_sampled)
        m_cache.release(*m_sampled);
    if (m_streamed)
        m_stream.close();
    m_sampled = nullptr;
    m_state = {};
    m_streamed = m_sounding = m_silent = m_leaving = m_finishing = m_paused = false;
}

bool SoundVoice::prepare()
{
    if (m_sounding || m_leaving || m_state.held)
        return false;
    if (m_streamed)
    {
        m_sounding = m_silent = !m_stream.ahead() && !m_stream.feed();
        return !m_silent;
    }
    const SoundSample::State state = m_cache.state(*m_sampled);
    m_sounding = m_silent = state == SoundSample::Failed;
    if (state != SoundSample::Ready)
        return false;
    const SoundHeader& header = m_sampled->header();
    const u32 first = std::min(u32(m_state.from * header.rate), header.frames - 1);
    A_CHK(alSourcei(m_source, AL_BUFFER, ALint(m_sampled->sample.buffer)));
    A_CHK(alSourcei(m_source, AL_LOOPING, m_state.looped));
    A_CHK(alSourcei(m_source, AL_SAMPLE_OFFSET, ALint(first)));
    return true;
}

void SoundVoice::started(double now)
{
    m_sounding = true;
    m_stood = float(std::max(now - m_begins, 0.));
}

bool SoundVoice::update(const Tick& tick)
{
    const bool quiet = m_leaving || m_state.held;
    // What waits for its moment waits on once it is let go: the device's clock knows no pause.
    if (quiet && m_sounding && m_due > tick.clock)
    {
        alSourceRewind(m_source);
        m_sounding = false;
    }
    if (!m_sounding)
    {
        if (m_leaving)
        {
            cut();
            return false;
        }
        if (quiet)
        {
            m_begins += tick.dt;
            if (m_due)
                m_due += ALint64SOFT(tick.dt * 1e9);
        }
        set_parameters(tick);
        return true;
    }

    // The source stops only once the mixer has had the silence the voice faded to.
    if (quiet && (m_fade <= 0.f || m_silent))
    {
        if (m_leaving)
        {
            cut();
            return false;
        }
        if (!m_paused)
            alSourcePause(m_source);
        m_paused = true;
        return true;
    }
    if (m_paused)
    {
        m_paused = false;
        if (!m_silent)
            alSourcePlay(m_source);
    }
    const float step = tick.dt / m_fade_time;
    m_fade = std::clamp(m_fade + (quiet ? -step : step), 0.f, 1.f);
    if (m_state.held)
        m_stood -= tick.dt;

    ALint state = AL_STOPPED;
    if (!m_silent)
        alGetSourcei(m_source, AL_SOURCE_STATE, &state);
    if (m_streamed && !m_silent)
    {
        m_stream.update();
        if (state == AL_STOPPED && !m_stream.over())
        {
            // It ran dry, and goes on from there with the next block.
            m_stood += tick.dt;
            state = AL_PLAYING;
        }
    }
    if (state != AL_PLAYING && (m_finishing || m_leaving))
    {
        cut();
        return false;
    }
    set_parameters(tick);
    return true;
}

void SoundVoice::set_parameters(const Tick& tick)
{
    const SoundVoiceState& s = m_state;
    const bool all = !m_sounding;

    Parameters to;
    to.position = { s.position.x, s.position.y, -s.position.z };
    to.min_distance = s.min_distance;
    to.max_distance = s.max_distance;
    to.rolloff = tick.rolloff;
    to.relative = s.flat;
    to.gain = s.gain;
    // What is no place in the world goes to the front speakers as it is, with no head between them and the listener:
    // two channels each to its own, one to both or nearer the side its place names, as loud as a sound of the world
    // that is there.
    const bool two = s.chain.parts[0]->header().channels == 2;
    to.direct = two || (s.flat && m_pans);
    if (to.direct && !two)
    {
        const float away = std::hypot(s.position.x, s.position.z);
        const float side = away > EPS_S ? s.position.x / away : 0.f;
        const float middle = .5f + AHEAD * (away > EPS_S ? s.position.z / away : 1.f);
        const float nearer = std::min(middle + .5f * std::abs(side), 1.f);
        const float farther = std::max(middle - .5f * std::abs(side), 0.f);
        to.pan = std::copysign(1.f - farther / nearer, side);
        to.gain *= nearer;
    }
    to.gain = std::clamp(to.gain * tick.volume, 0.f, 1.f) * m_fade;
    to.room = s.room && tick.effects;
    to.pitch = std::clamp(s.pitch, SLOWEST, FASTEST);
    to.occlusion = tick.effects ? -iFloor(s.occlusion) : 0;

    const Parameters& was = m_told;
    if (all || to.min_distance != was.min_distance)
        A_CHK(alSourcef(m_source, AL_REFERENCE_DISTANCE, to.min_distance));
    if (all || to.max_distance != was.max_distance)
        A_CHK(alSourcef(m_source, AL_MAX_DISTANCE, to.max_distance));
    if (all || to.rolloff != was.rolloff)
        A_CHK(alSourcef(m_source, AL_ROLLOFF_FACTOR, to.rolloff));
    if (all || !to.position.similar(was.position))
        A_CHK(alSource3f(m_source, AL_POSITION, to.position.x, to.position.y, to.position.z));
    if (all || to.relative != was.relative)
        A_CHK(alSourcei(m_source, AL_SOURCE_RELATIVE, to.relative));
    if (all || to.direct != was.direct)
    {
        A_CHK(alSourcei(m_source, AL_DIRECT_CHANNELS_SOFT, to.direct ? AL_REMIX_UNMATCHED_SOFT : AL_FALSE));
        if (m_pans)
            A_CHK(alSourcei(m_source, PANNING_ENABLED, to.direct));
    }
    if (m_pans && (all || !fsimilar(to.pan, was.pan)))
        A_CHK(alSourcef(m_source, PAN, to.pan));
    // Relative, or a quiet sound fades in audible steps.
    if (all || std::abs(to.gain - was.gain) > .01f * std::max(to.gain, was.gain))
        A_CHK(alSourcef(m_source, AL_GAIN, to.gain));
    else
        to.gain = was.gain;
    if (all || !fsimilar(to.pitch, was.pitch))
        A_CHK(alSourcef(m_source, AL_PITCH, to.pitch));
    if (all || to.room != was.room || std::abs(to.occlusion - was.occlusion) >= 25 || (!to.occlusion && was.occlusion))
        m_effects.set_source(m_source, to.room, to.occlusion);
    else
        to.occlusion = was.occlusion;
    m_told = to;
}
