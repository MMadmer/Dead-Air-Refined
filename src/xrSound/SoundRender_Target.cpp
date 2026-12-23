#include "stdafx.h"

#include "SoundCache.h"
#include "SoundDevice.h"
#include "SoundRender_Effects.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"
#include "SoundRender_Target.h"

namespace
{
// Of AL_SOFTX_source_panning, which the library's headers leave out.
constexpr ALenum PANNING_ENABLED = 0x19EC;
constexpr ALenum PAN = 0x19ED;

// How much louder than from the side the mixer's own stereo plays what is straight ahead, in either speaker.
constexpr float AHEAD = .0957f;
} // namespace

bool CSoundRender_Target::create()
{
    alGetError();
    alGenSources(1, &m_source);
    if (alGetError() != AL_NO_ERROR)
        return false;
    m_pans = alIsExtensionPresent("AL_SOFTX_source_panning");
    m_stream.create(m_source);
    return true;
}

void CSoundRender_Target::destroy()
{
    if (m_emitter || m_finishing)
        let_go();
    m_stream.destroy();
    alDeleteSources(1, &m_source);
}

void CSoundRender_Target::start(CSoundRender_Emitter* emitter)
{
    VERIFY(available());
    m_emitter = emitter;
    m_priority = emitter->priority();
    m_room = emitter->in_room();
    const SoundChain& chain = emitter->chain();
    m_sampled = chain.count == 1 && SoundCache::takes(*chain.parts[0]) ? chain.parts[0] : nullptr;
    if (m_sampled)
        m_cache.acquire(*m_sampled);
}

void CSoundRender_Target::begin()
{
    const bool looped = m_emitter->looped();
    if (m_sampled)
    {
        const u8 state = m_sampled->sample.state.load(std::memory_order_acquire);
        if (state == SoundSample::Decoding)
            return;
        if (state == SoundSample::Ready)
        {
            const SoundHeader& header = m_sampled->header();
            const u32 frame = u32(m_emitter->place() * header.rate);
            set_parameters(true);
            A_CHK(alSourcei(m_source, AL_BUFFER, ALint(m_sampled->sample.buffer)));
            A_CHK(alSourcei(m_source, AL_LOOPING, looped));
            A_CHK(alSourcei(m_source, AL_SAMPLE_OFFSET, ALint(std::min(frame, header.frames - 1))));
            A_CHK(alSourcePlay(m_source));
        }
    }
    else
    {
        if (m_stream.busy())
            return;
        set_parameters(true);
        A_CHK(alSourcei(m_source, AL_LOOPING, AL_FALSE));
        m_stream.start(m_emitter->chain(), m_emitter->place(), looped);
    }
    m_sounding = true;
}

void CSoundRender_Target::restart()
{
    if (!m_sounding)
        return;
    m_sounding = false;
    if (m_sampled)
        alSourceRewind(m_source);
    else
        m_stream.stop();
}

void CSoundRender_Target::stop()
{
    VERIFY(m_emitter);
    m_emitter = nullptr;
    let_go();
}

void CSoundRender_Target::finish()
{
    VERIFY(m_emitter);
    m_emitter = nullptr;
    m_priority = -1.f;
    if (m_sounding)
        m_finishing = true;
    else
        let_go();
}

void CSoundRender_Target::let_go()
{
    if (m_sampled)
    {
        alSourceRewind(m_source);
        alSourcei(m_source, AL_BUFFER, 0);
        m_cache.release(*m_sampled);
        m_sampled = nullptr;
    }
    else
        m_stream.stop();
    m_priority = -1.f;
    m_sounding = m_finishing = false;
}

void CSoundRender_Target::render()
{
    if (m_finishing)
    {
        ALint state = AL_STOPPED;
        alGetSourcei(m_source, AL_SOURCE_STATE, &state);
        if (state != AL_PLAYING)
            let_go();
        else if (!m_sampled)
            m_stream.update();
        return;
    }
    if (!m_emitter)
    {
        m_stream.tidy();
        return;
    }
    if (!m_sounding)
    {
        begin();
        return;
    }
    set_parameters(false);
    if (m_sampled)
        return;
    m_stream.update();
    if (double at; m_stream.take_resumed(at))
        m_emitter->resumed_at(at);
}

void CSoundRender_Target::set_parameters(bool all)
{
    const CSound_params& p = m_emitter->p_source;
    const bool flat = m_emitter->b2D;

    Parameters to;
    to.position = { p.position.x, p.position.y, -p.position.z };
    to.min_distance = p.min_distance;
    to.max_distance = p.max_distance;
    to.rolloff = psSoundRolloff;
    to.relative = flat;
    to.gain = std::clamp(m_emitter->smooth_volume, EPS_S, 1.f);
    // What is no place in the world goes to the front speakers as it is, with no head between them and the listener:
    // two channels each to its own, one to both or nearer the side its place names, as loud as a sound of the world
    // that is there.
    const bool two = m_emitter->chain().parts[0]->header().channels == 2;
    to.direct = two || (flat && m_pans);
    if (to.direct && !two)
    {
        const float away = std::hypot(p.position.x, p.position.z);
        const float side = away > EPS_S ? p.position.x / away : 0.f;
        const float middle = .5f + AHEAD * (away > EPS_S ? p.position.z / away : 1.f);
        const float nearer = std::min(middle + .5f * std::abs(side), 1.f);
        const float farther = std::max(middle - .5f * std::abs(side), 0.f);
        to.pan = std::copysign(1.f - farther / nearer, side);
        to.gain *= nearer;
    }
    to.room = m_room && psSoundFlags.test(ss_EFX);
    to.pitch = std::clamp(p.freq * (m_emitter->bIgnoringTimeFactor ? 1.f : psSoundTimeFactor), EPS_L, 100.f);
    // Muffling through the walls: the occluded share of the stock gain occlusion also takes the highs.
    if (!flat && psSoundFlags.test(ss_EFX))
    {
        const float share = (1.f - m_emitter->occluder_volume) / (1.f - psSoundOcclusionScale);
        to.occlusion = -iFloor(std::clamp(share, 0.f, 1.f) * psSoundOcclusionHF);
    }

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
