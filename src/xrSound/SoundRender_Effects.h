// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundRoom.h"

#include "Common/Noncopyable.hpp"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/efx.h>

#include <span>

// The rooms a sound rings in and the filters on its ways to the listener, over the effects extension of OpenAL (EFX):
// a reverb for every room that is heard.
class SoundEffects final : Noncopyable
{
public:
    static constexpr u32 SENDS = 2; // of a source: the rooms it is heard in at once

    struct Send
    {
        SoundTone tone{ 0.f, 1.f };
        u8 room{ SoundRooms::NONE };

        bool operator==(const Send&) const = default;
    };

    bool create();
    void destroy();

    // Every one that is heard, and which way the listener looks.
    void set_rooms(std::span<const SoundRoom> rooms, const Fvector& ahead, const Fvector& up, double now);
    // Every source is heard dry.
    void no_rooms();

    // What comes straight from a source, and what its rooms get of it.
    void set_direct(ALuint source, const SoundTone& tone);
    void set_send(ALuint source, u32 number, const Send& send);

private:
    struct Reverb
    {
        // A change of these is a change of the reverb: the mixer fades from one to another.
        float decay_time, decay_hf_ratio, diffusion;

        float gain, gain_hf;
        float reflections_gain, reflections_delay;
        Fvector reflections_pan;
        float late_gain, late_delay;
        Fvector late_pan;
    };

    struct Slot
    {
        ALuint name{}, effect{};
        Reverb reverb{};
        double reshaped{};
        bool set{};
    };

    LPALGENEFFECTS alGenEffects{};
    LPALDELETEEFFECTS alDeleteEffects{};
    LPALEFFECTI alEffecti{};
    LPALEFFECTF alEffectf{};
    LPALEFFECTFV alEffectfv{};
    LPALGENFILTERS alGenFilters{};
    LPALDELETEFILTERS alDeleteFilters{};
    LPALFILTERI alFilteri{};
    LPALFILTERF alFilterf{};
    LPALGENAUXILIARYEFFECTSLOTS alGenAuxiliaryEffectSlots{};
    LPALDELETEAUXILIARYEFFECTSLOTS alDeleteAuxiliaryEffectSlots{};
    LPALAUXILIARYEFFECTSLOTI alAuxiliaryEffectSloti{};

    ALuint m_filter{};
    std::array<Slot, SoundRooms::HEARD> m_slots;

    bool load_functions();
    void apply(Slot& slot, Reverb reverb, double now);
    void set_filter(const SoundTone& tone);
};
