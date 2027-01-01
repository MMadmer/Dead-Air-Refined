// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"
#include "SoundRender_Effects.h"

#include "xrCore/Tuning.h"

namespace
{
// The mixer fades from one reverb to another when its shape changes, and must not be asked for the next before it is
// through: a room that changes all the time does it in steps (configs\engine\sound_mixing.ltx).
struct SoundReverbData
{
    double reshaped;
    float shape_step, level_step, side_step;

    void Read(const Tuning::Section& in)
    {
        read_seconds(in, reshaped, "reshaped");
        in(shape_step, "shape_step");
        in(level_step, "level_step");
        in(side_step, "side_step");
    }
};
const Tuning::Table<SoundReverbData> g_sound_reverb{"engine_sound_reverb"};

bool differs(float a, float b) { return std::abs(a - b) > g_sound_reverb->shape_step * std::max(a, b); }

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
        LOAD(alEffectfv) && LOAD(alGenFilters) && LOAD(alDeleteFilters) && LOAD(alFilteri) && LOAD(alFilterf) &&
        LOAD(alGenAuxiliaryEffectSlots) && LOAD(alDeleteAuxiliaryEffectSlots) && LOAD(alAuxiliaryEffectSloti);
#undef LOAD
}

bool SoundEffects::create()
{
    if (!load_functions())
        return false;

    alGetError();
    for (Slot& slot : m_slots)
    {
        alGenEffects(1, &slot.effect);
        alEffecti(slot.effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
        // What the air takes on the way is taken by the sound engine.
        alEffectf(slot.effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, 1.f);
        alGenAuxiliaryEffectSlots(1, &slot.name);
    }
    alGenFilters(1, &m_filter);
    alFilteri(m_filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
    return alGetError() == AL_NO_ERROR;
}

void SoundEffects::destroy()
{
    for (Slot& slot : m_slots)
    {
        if (slot.name)
            alDeleteAuxiliaryEffectSlots(1, &slot.name);
        if (slot.effect)
            alDeleteEffects(1, &slot.effect);
        slot = {};
    }
    if (m_filter)
        alDeleteFilters(1, &m_filter);
    m_filter = 0;
}

void SoundEffects::set_rooms(std::span<const SoundRoom> rooms, const Fvector& ahead, const Fvector& up, double now)
{
    Fvector right;
    right.crossproduct(up, ahead);
    // The effect turns with the head.
    const auto seen = [&](const Fvector& from) {
        Fvector pan{ from.dotproduct(right), from.dotproduct(up), from.dotproduct(ahead) };
        if (const float length = pan.magnitude(); length > 1.f)
            pan.div(length);
        return pan;
    };
    const float most = SoundRoom::share_most();
    for (size_t i = 0; i < rooms.size() && i < m_slots.size(); ++i)
    {
        const SoundRoom& room = rooms[i];
        apply(m_slots[i],
        {
            .decay_time = std::clamp(room.decay, AL_EAXREVERB_MIN_DECAY_TIME, AL_EAXREVERB_MAX_DECAY_TIME),
            .decay_hf_ratio =
                std::clamp(room.decay_highs, AL_EAXREVERB_MIN_DECAY_HFRATIO, AL_EAXREVERB_MAX_DECAY_HFRATIO),
            .diffusion = std::clamp(room.diffusion, 0.f, 1.f),
            .gain = std::clamp(room.gain, 0.f, 1.f),
            .gain_hf = std::clamp(room.highs, 0.f, 1.f),
            .reflections_gain = std::clamp(room.early * most, 0.f, AL_EAXREVERB_MAX_REFLECTIONS_GAIN),
            .reflections_delay = std::clamp(room.early_delay, 0.f, AL_EAXREVERB_MAX_REFLECTIONS_DELAY),
            .reflections_pan = seen(room.early_from),
            .late_gain = std::clamp(room.late * most, 0.f, AL_EAXREVERB_MAX_LATE_REVERB_GAIN),
            .late_delay = std::clamp(room.late_delay, 0.f, AL_EAXREVERB_MAX_LATE_REVERB_DELAY),
            .late_pan = seen(room.late_from),
        }, now);
    }
}

void SoundEffects::apply(Slot& slot, Reverb reverb, double now)
{
    const Reverb& was = slot.reverb;
    const bool reshaped = !slot.set || differs(reverb.decay_time, was.decay_time) ||
        differs(reverb.decay_hf_ratio, was.decay_hf_ratio) || differs(reverb.diffusion, was.diffusion);
    if (!reshaped || (slot.set && now - slot.reshaped < g_sound_reverb->reshaped))
    {
        reverb.decay_time = was.decay_time;
        reverb.decay_hf_ratio = was.decay_hf_ratio;
        reverb.diffusion = was.diffusion;
    }
    else
        slot.reshaped = now;
    const float side_step = g_sound_reverb->side_step;
    const auto same = [step = g_sound_reverb->level_step](float a, float b) {
        return std::abs(a - b) <= step * std::max(std::abs(a), std::abs(b));
    };
    if (slot.set && reverb.decay_time == was.decay_time && reverb.decay_hf_ratio == was.decay_hf_ratio &&
        reverb.diffusion == was.diffusion && same(reverb.gain, was.gain) && same(reverb.gain_hf, was.gain_hf) &&
        same(reverb.reflections_gain, was.reflections_gain) && same(reverb.reflections_delay, was.reflections_delay) &&
        same(reverb.late_gain, was.late_gain) && same(reverb.late_delay, was.late_delay) &&
        reverb.reflections_pan.similar(was.reflections_pan, side_step) &&
        reverb.late_pan.similar(was.late_pan, side_step))
        return;
    slot.reverb = reverb;
    slot.set = true;

    const ALuint effect = slot.effect;
    A_CHK(alEffectf(effect, AL_EAXREVERB_GAIN, reverb.gain));
    A_CHK(alEffectf(effect, AL_EAXREVERB_GAINHF, reverb.gain_hf));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_TIME, reverb.decay_time));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, reverb.decay_hf_ratio));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DIFFUSION, reverb.diffusion));
    A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, reverb.reflections_gain));
    A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, reverb.reflections_delay));
    A_CHK(alEffectfv(effect, AL_EAXREVERB_REFLECTIONS_PAN, &reverb.reflections_pan.x));
    A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, reverb.late_gain));
    A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, reverb.late_delay));
    A_CHK(alEffectfv(effect, AL_EAXREVERB_LATE_REVERB_PAN, &reverb.late_pan.x));

    // The slot takes a copy of the effect: it changes at once, as a whole.
    A_CHK(alAuxiliaryEffectSloti(slot.name, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effect)));
}

void SoundEffects::no_rooms()
{
    for (Slot& slot : m_slots)
        if (std::exchange(slot.set, false))
            A_CHK(alAuxiliaryEffectSloti(slot.name, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL));
}

// A source takes a copy of the filter.
void SoundEffects::set_filter(const SoundTone& tone)
{
    A_CHK(alFilterf(m_filter, AL_LOWPASS_GAIN, std::clamp(tone.gain, 0.f, 1.f)));
    A_CHK(alFilterf(m_filter, AL_LOWPASS_GAINHF, std::clamp(tone.highs, 0.f, 1.f)));
}

void SoundEffects::set_direct(ALuint source, const SoundTone& tone)
{
    set_filter(tone);
    A_CHK(alSourcei(source, AL_DIRECT_FILTER, static_cast<ALint>(m_filter)));
}

void SoundEffects::set_send(ALuint source, u32 number, const Send& send)
{
    if (send.room >= m_slots.size())
    {
        A_CHK(alSource3i(source, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, ALint(number), AL_FILTER_NULL));
        return;
    }
    set_filter(send.tone);
    A_CHK(alSource3i(source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(m_slots[send.room].name), ALint(number),
        static_cast<ALint>(m_filter)));
}
