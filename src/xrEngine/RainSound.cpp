// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "RainSound.h"

#include "xrCore/Tuning.h"
#include "xrSound/SoundTypes.h"

namespace
{
struct RainHeard
{
    shared_str outside, on_roof;
    float away, rise, of_a_side, fades_out;
    float lowest_roof, roof_nearby, roof_heard, roof_gain;
    float drums, deadens;
    float silent, begins;

    void Read(const Tuning::Section& in)
    {
        in(outside, "outside");
        in(on_roof, "on_roof");
        in(away, "away");
        in(rise, "rise", -1.f, 1.f);
        in(of_a_side, "of_a_side");
        in(fades_out, "fades_out");
        in(lowest_roof, "lowest_roof");
        in(roof_nearby, "roof_nearby");
        in(roof_heard, "roof_heard");
        in(roof_gain, "roof_gain");
        in(drums, "drums");
        in(deadens, "deadens");
        in(silent, "silent");
        in(begins, "begins");
    }
};
const Tuning::Table<RainHeard> g_rain_heard{"engine_rain_sound"};
} // namespace

void CRainSound::create()
{
    for (ref_sound& side : m_outside)
        side.create(g_rain_heard->outside.c_str(), st_Effect, sg_Undefined);
    // The roof has let through what it does: nothing is to muffle it again.
    for (ref_sound& drop : m_on_roof)
        drop.create(g_rain_heard->on_roof.c_str(), st_Effect, SOUND_TYPE_WORLD_AMBIENT);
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
        side.set_range(g_rain_heard->away, g_rain_heard->away * g_rain_heard->fades_out);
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
    const RainHeard& heard = *g_rain_heard;
    const Fvector& listener = GEnv.Sound->listener_position();
    const float level = _sqrt(1.f - _sqr(heard.rise));
    for (u32 i = 0; i < SIDES; ++i)
    {
        const float turn = PI_MUL_2 * float(i) / float(SIDES);
        m_outside[i].set_position(
            Fvector(listener).mad(Fvector{ _sin(turn) * level, heard.rise, _cos(turn) * level }, heard.away));
        m_outside[i].set_volume(volume * heard.of_a_side);
    }

    const SoundRoof& roof = GEnv.Sound->roof();
    const float taken = -10.f * log10f(_max(roof.through, 1e-6f));
    const float rings = powf(10.f, -_max(taken - heard.drums, 0.f) * heard.deadens / 20.f);
    const float loudness = volume * roof.cover * rings;
    if (!m_on_roof[0]._feedback())
    {
        if (loudness < heard.silent * heard.begins)
            return;
        begin(m_on_roof, 0);
    }
    else if (loudness < heard.silent)
    {
        for (ref_sound& drop : m_on_roof)
            drop.stop_deferred();
        return;
    }
    const float height = _max(roof.height, heard.lowest_roof);
    for (u32 i = 0; i < DROPS; ++i)
    {
        const float turn = PI_MUL_2 * float(i) / float(DROPS);
        m_on_roof[i].set_position(
            Fvector(listener).add(Fvector{ _sin(turn) * height, height, _cos(turn) * height }));
        m_on_roof[i].set_range(heard.roof_nearby, heard.roof_heard);
        m_on_roof[i].set_volume(loudness * _sqrt(1.f / float(DROPS)) * heard.roof_gain);
    }
}
