// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "RainSound.h"

#include "xrServerEntities/ai_sounds.h"

namespace
{
constexpr float AWAY = 25.f;      // metres to where a side of the rain is heard from
constexpr float RISE = .35f;      // the sine of how high that is
constexpr float OF_A_SIDE = .82f; // six sides together are as loud as the recording played flat

constexpr float LOWEST_ROOF = 1.5f, ROOF_NEARBY = 3.f; // metres; under a nearer roof the drops are as loud as they get
// The decibels a roof takes from a sound tell how it rings: a sheet of metal or slate drums, concrete hardly does, and
// of two storeys next to nothing is left.
constexpr float DRUMS = 12.f, DEADENS = 2.f;
constexpr float SILENT = .003f;
} // namespace

void CRainSound::create()
{
    for (ref_sound& side : m_outside)
        side.create("ambient" DELIMITER "rain", st_Effect, sg_Undefined);
    // The roof has let through what it does: nothing is to muffle it again.
    for (ref_sound& drop : m_on_roof)
        drop.create("ambient" DELIMITER "rainonroof", st_Effect, SOUND_TYPE_WORLD_AMBIENT);
}

void CRainSound::destroy()
{
    for (ref_sound& side : m_outside)
        side.destroy();
    for (ref_sound& drop : m_on_roof)
        drop.destroy();
}

void CRainSound::begin(std::span<ref_sound> sounds, u32 flags)
{
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        sounds[i].play(nullptr, sm_Looped | sm_Point | flags);
        sounds[i].set_volume(0.f);
        if (sounds[i]._feedback())
            sounds[i].set_time(sounds[i].get_length_sec() * float(i) / float(sounds.size()));
    }
}

void CRainSound::play()
{
    begin(m_outside, sm_OpenAir);
    for (ref_sound& side : m_outside)
        side.set_range(AWAY, AWAY * 4.f);
}

void CRainSound::stop()
{
    for (ref_sound& side : m_outside)
        side.stop();
    for (ref_sound& drop : m_on_roof)
        drop.stop();
}

void CRainSound::update(float volume)
{
    const Fvector& listener = GEnv.Sound->listener_position();
    const float level = _sqrt(1.f - _sqr(RISE));
    for (u32 i = 0; i < SIDES; ++i)
    {
        const float turn = PI_MUL_2 * float(i) / float(SIDES);
        m_outside[i].set_position(
            Fvector(listener).mad(Fvector{ _sin(turn) * level, RISE, _cos(turn) * level }, AWAY));
        m_outside[i].set_volume(volume * OF_A_SIDE);
    }

    const SoundRoof& roof = GEnv.Sound->roof();
    const float taken = -10.f * log10f(_max(roof.through, 1e-6f));
    const float rings = powf(10.f, -_max(taken - DRUMS, 0.f) * DEADENS / 20.f);
    const float loudness = volume * roof.cover * rings;
    if (!m_on_roof[0]._feedback())
    {
        if (loudness < SILENT * 2.f)
            return;
        begin(m_on_roof, 0);
    }
    else if (loudness < SILENT)
    {
        for (ref_sound& drop : m_on_roof)
            drop.stop_deferred();
        return;
    }
    const float height = _max(roof.height, LOWEST_ROOF);
    for (u32 i = 0; i < DROPS; ++i)
    {
        const float turn = PI_MUL_2 * float(i) / float(DROPS);
        m_on_roof[i].set_position(
            Fvector(listener).add(Fvector{ _sin(turn) * height, height, _cos(turn) * height }));
        m_on_roof[i].set_range(ROOF_NEARBY, 60.f);
        m_on_roof[i].set_volume(loudness * _sqrt(1.f / float(DROPS)) * 2.f);
    }
}
