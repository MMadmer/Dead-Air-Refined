// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/efx.h>

class CSoundRender_Environment;

// The room the listener is in and the muffling of the sources, over the effects extension of OpenAL (EFX): one reverb
// that every source of the world is sent to.
class SoundEffects final : Noncopyable
{
    struct Reverb
    {
        float gain, gain_hf;
        float decay_time, decay_hf_ratio;
        float reflections_gain, reflections_delay;
        float late_gain, late_delay;
        float diffusion;
        float air_absorption_gain_hf;
        float room_rolloff_factor;

        bool operator==(const Reverb&) const = default;
    };

    LPALGENEFFECTS alGenEffects{};
    LPALDELETEEFFECTS alDeleteEffects{};
    LPALEFFECTI alEffecti{};
    LPALEFFECTF alEffectf{};
    LPALGENFILTERS alGenFilters{};
    LPALDELETEFILTERS alDeleteFilters{};
    LPALFILTERI alFilteri{};
    LPALFILTERF alFilterf{};
    LPALGENAUXILIARYEFFECTSLOTS alGenAuxiliaryEffectSlots{};
    LPALDELETEAUXILIARYEFFECTSLOTS alDeleteAuxiliaryEffectSlots{};
    LPALAUXILIARYEFFECTSLOTI alAuxiliaryEffectSloti{};

    ALuint m_effect{};
    ALuint m_filter{};
    ALuint m_slot{};
    Reverb m_reverb{};
    bool m_reverb_set{};

    bool load_functions();
    void apply(const Reverb& reverb);

public:
    bool create();
    void destroy();

    void set_room(const CSoundRender_Environment& env);
    // Every source is heard dry.
    void no_room();

    // Whether a source is heard in the room, and the highs it loses through the walls (mB, 0 - none).
    void set_source(ALuint source, bool room, int occlusion);
};
