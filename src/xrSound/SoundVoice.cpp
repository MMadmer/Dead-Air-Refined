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
constexpr float LOUDEST = 16.f; // times the full scale: what is quiet may be raised, and a sample may hold less

constexpr float TURN = .01f; // radians: a pair of channels that turns by less stays where it is

constexpr float FORESIGHT = .03f; // seconds the mix hears a voice ahead
constexpr float RANGE_SETTLES = .3f; // seconds to 63 % of a change

// One channel in the two front speakers: how loud in the one its place is nearer to, and how far it leans that way.
struct FrontPan
{
    float nearer{}, pan{};
};

FrontPan front_pan(const Fvector& place)
{
    const float away = std::hypot(place.x, place.z);
    const float side = away > EPS_S ? place.x / away : 0.f;
    const float middle = .5f + AHEAD * (away > EPS_S ? place.z / away : 1.f);
    const float nearer = std::min(middle + .5f * std::abs(side), 1.f);
    const float farther = std::max(middle - .5f * std::abs(side), 0.f);
    return { nearer, std::copysign(1.f - farther / nearer, side) };
}
} // namespace

bool SoundVoice::create()
{
    alGetError();
    alGenSources(1, &m_source);
    if (alGetError() != AL_NO_ERROR)
        return false;
    m_pans = alIsExtensionPresent("AL_SOFTX_source_panning");
    // Two channels that are told no place of their own come from the one the source is at.
    alSourcei(m_source, AL_SOURCE_SPATIALIZE_SOFT, AL_TRUE);
    // How far a sound carries, and what of it, is worked out before it comes here.
    alSourcei(m_source, AL_AUXILIARY_SEND_FILTER_GAIN_AUTO, AL_FALSE);
    alSourcei(m_source, AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO, AL_FALSE);
    alSourcef(m_source, AL_MAX_GAIN, LOUDEST);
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
    m_fade = state.from > HALFWAY || state.fade_in > 0.f ? 0.f : 1.f;
    m_fade_time = std::max(state.fade_in, FADE);
    m_level = 0.f;
    m_range = 1.f;
    m_sample = SoundSample::Absent;
    m_lag = m_stood = 0.f;
    m_streamed = state.feed || state.streamed || state.chain.count != 1 ||
        !SoundCache::takes(*state.chain.parts[0], state.looped, state.rule && state.rule->shared);
    if (state.feed)
        m_stream.open(m_source, *state.feed);
    else if (m_streamed)
    {
        m_cache.examine(*state.chain.first);
        for (u32 i = 0; i < state.chain.count; ++i)
            m_cache.examine(*state.chain.parts[i]);
        m_stream.open(m_source, state.chain, state.from, state.looped);
    }
    else
        m_cache.acquire(*(m_sampled = state.chain.parts[0]));
}

// Once everything it plays is known; a film is as loud as it is.
void SoundVoice::find_level()
{
    if (m_state.feed)
    {
        m_level = 1.f;
        return;
    }
    const SoundChain& chain = m_state.chain;
    if (!chain.first->findings())
        return;
    for (u32 i = 0; i < chain.count; ++i)
        if (!chain.parts[i]->findings())
            return;
    if (m_state.beside && !m_state.beside->findings())
        return;
    m_level = m_state.rule ? chain.first->level(*m_state.rule, m_state.beside) : 1.f;
}

void SoundVoice::leave(float seconds, float lag)
{
    m_leaving = true;
    fade_over(seconds);
    m_lag = lag;
}

// From where it is.
void SoundVoice::fade_over(float seconds)
{
    const float heard = fade();
    m_fade_time = seconds;
    m_fade = seconds > FADE ? std::asin(heard) / PI_DIV_2 : heard;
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
        if (m_level <= 0.f)
            return false;
        m_sounding = m_silent = !m_stream.ahead() && !m_stream.feed();
        return !m_silent;
    }
    m_sounding = m_silent = m_sample == SoundSample::Failed;
    if (m_sample != SoundSample::Ready)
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

void SoundVoice::measure(SoundMix& mix, SoundRanges range, const Tick& tick)
{
    if (m_sampled && !m_sounding)
        m_sample = m_cache.state(*m_sampled);
    if (m_level <= 0.f)
        find_level();
    if (m_paused || m_state.held || m_due > tick.clock + ALint64SOFT(FORESIGHT * 1e9))
        return;
    const float ahead = FORESIGHT * std::clamp(m_state.pitch, SLOWEST, FASTEST);
    SoundLevel level;
    float loudest = 0.f;
    if (m_streamed)
    {
        level = m_stream.next_level(ahead);
        loudest = m_stream.loudest();
    }
    else if (m_sample == SoundSample::Ready)
    {
        const SoundHeader& header = m_sampled->header();
        ALint frame = ALint(m_state.from * header.rate);
        if (m_sounding)
            alGetSourcei(m_source, AL_SAMPLE_OFFSET, &frame);
        const float whole = float(header.frames);
        level = level_ahead(m_sampled->sample.levels, float(frame) / whole, ahead * float(header.rate) / whole,
            m_state.looped);
        loudest = m_sampled->sample.loudest;
    }
    if (loudest <= 0.f)
        return;

    // The range goes by how loud the sound is as a whole: what is loud and quiet in it stays so.
    float gain = std::clamp(m_state.gain, 0.f, LOUDEST) * m_state.direct.gain * m_level;
    const float aim = decibels_to_gain(mix.range(range, m_state.bus).change(energy_to_loudness(loudest * gain * gain)));
    m_range = m_sounding ? m_range + (aim - m_range) * (1.f - std::exp(-tick.dt / RANGE_SETTLES)) : aim;
    if (m_state.flat && channels() == 1)
        gain *= front_pan(m_state.position).nearer;
    mix.add(m_state.bus, level, gain * m_range * fade() * tick.volume);
}

bool SoundVoice::update(const Tick& tick, const SoundMix::Buses& buses)
{
    m_lag = std::max(m_lag - tick.dt, 0.f);
    const bool quiet = (m_leaving && m_lag <= 0.f) || m_state.held;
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
        set_parameters(tick, buses);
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
    const float step = tick.dt / (m_state.held ? FADE : m_fade_time);
    m_fade = std::clamp(m_fade + (quiet ? -step : step), 0.f, 1.f);
    if (m_fade >= 1.f && !m_leaving)
        m_fade_time = FADE;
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
    set_parameters(tick, buses);
    return true;
}

void SoundVoice::set_parameters(const Tick& tick, const SoundMix::Buses& buses)
{
    const SoundVoiceState& s = m_state;
    const bool all = !m_sounding;

    Parameters to;
    to.position = { s.position.x, s.position.y, -s.position.z };
    to.size = s.size;
    to.relative = s.flat;
    // (A recording's own volume may be over one: the level its rule gives it counts on that.)
    to.gain = std::clamp(s.gain, 0.f, LOUDEST);
    // What is no place in the world goes to the front speakers as it is, with no head between them and the listener:
    // two channels each to its own, one to both or nearer the side its place names, as loud as a sound of the world
    // that is there.
    const bool two = channels() == 2;
    to.unfiltered = s.flat && (two || m_pans);
    if (to.unfiltered && !two)
    {
        const FrontPan pan = front_pan(s.position);
        to.pan = pan.pan;
        to.gain *= pan.nearer;
    }
    to.gain *= m_level * m_range * tick.volume * buses.gains[s.bus] * fade();
    if (m_sample == SoundSample::Ready)
        to.gain *= m_sampled->sample.scale;
    to.turn = s.turn;
    to.pitch = std::clamp(s.pitch, SLOWEST, FASTEST);
    to.direct = s.direct;
    if (tick.effects)
        to.sends = s.sends;
    else
        to.direct.highs = 1.f;
    // The same filter on every voice of a bus is one filter on the bus.
    const float highs = buses.highs[s.bus];
    to.direct.highs *= highs;
    for (SoundEffects::Send& send : to.sends)
        send.tone.highs *= highs;

    // Relative, or what is quiet changes in audible steps.
    const auto changed = [all](float a, float b) { return all || std::abs(a - b) > .01f * std::max(a, b); };
    const auto retoned = [&changed](const SoundTone& a, const SoundTone& b) {
        return changed(a.gain, b.gain) || changed(a.highs, b.highs);
    };

    const Parameters& was = m_told;
    if (all || !to.position.similar(was.position))
        A_CHK(alSource3f(m_source, AL_POSITION, to.position.x, to.position.y, to.position.z));
    if (changed(to.size, was.size))
        A_CHK(alSourcef(m_source, AL_SOURCE_RADIUS, to.size));
    else
        to.size = was.size;
    if (two && !s.flat && (all || std::abs(to.turn - was.turn) > TURN))
    {
        // Counted to the left from where the listener looks: the left channel's and the right one's.
        const auto wrapped = [](float angle) { return std::remainder(angle, PI_MUL_2); };
        const ALfloat angles[] = { wrapped(PI_DIV_2 - to.turn), wrapped(-PI_DIV_2 - to.turn) };
        A_CHK(alSourcefv(m_source, AL_STEREO_ANGLES, angles));
    }
    else
        to.turn = was.turn;
    if (all || to.relative != was.relative)
        A_CHK(alSourcei(m_source, AL_SOURCE_RELATIVE, to.relative));
    if (all || to.unfiltered != was.unfiltered)
    {
        A_CHK(alSourcei(m_source, AL_DIRECT_CHANNELS_SOFT, to.unfiltered ? AL_REMIX_UNMATCHED_SOFT : AL_FALSE));
        if (m_pans)
            A_CHK(alSourcei(m_source, PANNING_ENABLED, to.unfiltered));
    }
    if (m_pans && (all || !fsimilar(to.pan, was.pan)))
        A_CHK(alSourcef(m_source, PAN, to.pan));
    if (changed(to.gain, was.gain))
        A_CHK(alSourcef(m_source, AL_GAIN, to.gain));
    else
        to.gain = was.gain;
    if (all || !fsimilar(to.pitch, was.pitch))
        A_CHK(alSourcef(m_source, AL_PITCH, to.pitch));
    if (retoned(to.direct, was.direct))
        m_effects.set_direct(m_source, to.direct);
    else
        to.direct = was.direct;
    for (u32 i = 0; i < SoundEffects::SENDS; ++i)
    {
        if (to.sends[i].room != was.sends[i].room || retoned(to.sends[i].tone, was.sends[i].tone))
            m_effects.set_send(m_source, i, to.sends[i]);
        else
            to.sends[i] = was.sends[i];
    }
    m_told = to;
}
