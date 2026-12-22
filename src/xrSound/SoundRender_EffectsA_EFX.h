// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundRender_CoreA.h"
#include "SoundRender_Effects.h"
#include "SoundRender_Environment.h"

#include <efx.h>

// The room and the muffling of the sources over OpenAL's effects extension (ALC_EXT_EFX): one reverb that every source
// is sent to.
class CSoundRender_EffectsA_EFX final : public CSoundRender_Effects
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
    bool m_initialized{};

    bool load_functions();
    void apply(const Reverb& reverb);

public:
    explicit CSoundRender_EffectsA_EFX(ALCdevice* device);
    ~CSoundRender_EffectsA_EFX() override;

    bool initialized() const override { return m_initialized; }

    void set_listener(const CSoundRender_Environment& env) override;
    void disable_listener() override;

    void attach_source(u32 source) override;
    void set_source_occlusion(u32 source, int occlusion) override;
};
