// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"
#include "SoundRender_Effects.h"
#include "SoundRender_Environment.h"

namespace
{
// The levels of the environments are in hundredths of a decibel.
float level_to_gain(float level, float min = 0.f, float max = 1.f)
{
    return std::clamp(level <= -10000.f ? 0.f : std::pow(10.f, level / 2000.f), min, max);
}

template <typename Function>
bool load(Function& function, pcstr name)
{
    function = reinterpret_cast<Function>(alGetProcAddress(name));
    return function;
}
} // namespace

bool SoundEffects::load_functions()
{
#define LOAD(name) load(name, #name)
    return LOAD(alGenEffects) && LOAD(alDeleteEffects) && LOAD(alEffecti) && LOAD(alEffectf) &&
        LOAD(alGenFilters) && LOAD(alDeleteFilters) && LOAD(alFilteri) && LOAD(alFilterf) &&
        LOAD(alGenAuxiliaryEffectSlots) && LOAD(alDeleteAuxiliaryEffectSlots) && LOAD(alAuxiliaryEffectSloti);
#undef LOAD
}

bool SoundEffects::create()
{
    if (!load_functions())
        return false;

    alGetError();
    alGenEffects(1, &m_effect);
    alEffecti(m_effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
    alGenFilters(1, &m_filter);
    alFilteri(m_filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
    alGenAuxiliaryEffectSlots(1, &m_slot);
    return alGetError() == AL_NO_ERROR;
}

void SoundEffects::destroy()
{
    if (m_slot)
        alDeleteAuxiliaryEffectSlots(1, &m_slot);
    if (m_filter)
        alDeleteFilters(1, &m_filter);
    if (m_effect)
        alDeleteEffects(1, &m_effect);
    m_slot = m_filter = m_effect = 0;
    m_reverb_set = false;
}

void SoundEffects::set_room(const CSoundRender_Environment& env)
{
    apply(
    {
        .gain = level_to_gain(std::floor(env.Room)),
        .gain_hf = level_to_gain(std::floor(env.RoomHF)),
        .decay_time = env.DecayTime,
        .decay_hf_ratio = env.DecayHFRatio,
        .reflections_gain = level_to_gain(std::floor(env.Reflections), 0.f, AL_EAXREVERB_MAX_REFLECTIONS_GAIN),
        .reflections_delay = env.ReflectionsDelay,
        .late_gain = level_to_gain(std::floor(env.Reverb), 0.f, AL_EAXREVERB_MAX_LATE_REVERB_GAIN),
        .late_delay = env.ReverbDelay,
        .diffusion = env.EnvironmentDiffusion,
        .air_absorption_gain_hf = level_to_gain(env.AirAbsorptionHF, AL_EAXREVERB_MIN_AIR_ABSORPTION_GAINHF),
        .room_rolloff_factor = env.RoomRolloffFactor,
    });
}

void SoundEffects::apply(const Reverb& reverb)
{
    if (m_reverb_set && m_reverb == reverb)
        return;

    m_reverb = reverb;
    m_reverb_set = true;

    A_CHK(alEffectf(m_effect, AL_EAXREVERB_GAIN, reverb.gain));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_GAINHF, reverb.gain_hf));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_DECAY_TIME, reverb.decay_time));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_DECAY_HFRATIO, reverb.decay_hf_ratio));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_REFLECTIONS_GAIN, reverb.reflections_gain));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_REFLECTIONS_DELAY, reverb.reflections_delay));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_LATE_REVERB_GAIN, reverb.late_gain));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_LATE_REVERB_DELAY, reverb.late_delay));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_DIFFUSION, reverb.diffusion));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, reverb.air_absorption_gain_hf));
    A_CHK(alEffectf(m_effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, reverb.room_rolloff_factor));

    // The slot takes a copy of the effect: it changes at once, as a whole.
    A_CHK(alAuxiliaryEffectSloti(m_slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(m_effect)));
}

void SoundEffects::no_room()
{
    if (!m_reverb_set)
        return;

    m_reverb_set = false;
    A_CHK(alAuxiliaryEffectSloti(m_slot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL));
}

// The occlusion takes the highs of both paths; the room hears a source behind a wall quieter by a half of it as well.
void SoundEffects::set_source(ALuint source, bool room, int occlusion)
{
    const auto slot = static_cast<ALint>(room ? m_slot : AL_EFFECTSLOT_NULL);
    if (!occlusion)
    {
        A_CHK(alSourcei(source, AL_DIRECT_FILTER, AL_FILTER_NULL));
        A_CHK(alSource3i(source, AL_AUXILIARY_SEND_FILTER, slot, 0, AL_FILTER_NULL));
        return;
    }

    const auto level = static_cast<float>(occlusion);

    // A source takes a copy of the filter.
    A_CHK(alFilterf(m_filter, AL_LOWPASS_GAINHF, level_to_gain(level)));
    A_CHK(alFilterf(m_filter, AL_LOWPASS_GAIN, 1.f));
    A_CHK(alSourcei(source, AL_DIRECT_FILTER, static_cast<ALint>(m_filter)));

    A_CHK(alFilterf(m_filter, AL_LOWPASS_GAIN, level_to_gain(level * 0.5f)));
    A_CHK(alSource3i(source, AL_AUXILIARY_SEND_FILTER, slot, 0, static_cast<ALint>(m_filter)));
}
