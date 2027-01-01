// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "EffectSounds.h"

#include "xrCore/Tuning.h"

namespace
{
struct EffectSoundsRules
{
    u32 most_begin, most_takes;

    void Read(const Tuning::Section& in)
    {
        in(most_begin, "most_begin");
        in(most_takes, "most_takes", 1);
    }
};
const Tuning::Table<EffectSoundsRules> g_effect_sounds{"engine_effect_sounds"};
} // namespace

const std::vector<ref_sound>& EffectSounds::takes_of(const std::string_view name)
{
    const auto known = m_known.find(name);
    if (known != m_known.end())
        return known->second;
    const std::string own(name);
    std::vector<ref_sound>& takes = m_known[own];
    // Those who live by their ears do not hear effects.
    for (const xr_string& take : GEnv.Sound->series(own.c_str(), g_effect_sounds->most_takes))
        takes.emplace_back().create(take.c_str(), st_Effect, sg_Undefined);
    if (takes.empty())
        Msg("! [effects] there is no sound '%s'", own.c_str());
    return takes;
}

void EffectSounds::Take(const effects::Player& player)
{
    using Deed = effects::Played::Deed;
    u32 begun = 0;
    for (const effects::Sounding& it : player.sounds())
    {
        if (it.deed != Deed::Begins)
        {
            const auto known = m_going.find(it.ticket);
            if (known == m_going.end() || known->second.ends)
                continue;
            if (it.deed == Deed::Ends)
            {
                known->second.ends = true;
                known->second.sound.stop_deferred();
                continue;
            }
            known->second.sound.set_position(it.position);
            known->second.sound.set_volume(it.volume);
            known->second.sound.set_frequency(it.pitch);
            continue;
        }
        const std::vector<ref_sound>& takes = takes_of(it.name);
        if (takes.empty() || (!it.repeats && ++begun > g_effect_sounds->most_begin))
            continue;
        const ref_sound& take = takes[Random.randI(int(takes.size()))];
        if (!it.ticket)
        {
            Fvector position = it.position;
            float volume = it.volume, pitch = it.pitch;
            ref_sound(take).play_no_feedback(nullptr, 0, 0, &position, &volume, &pitch);
            continue;
        }
        Going& going = m_going[it.ticket];
        going.whose = it.whose;
        going.repeats = it.repeats;
        going.sound.clone(take, st_Effect, sg_Undefined);
        going.sound.play_at_pos(nullptr, it.position, it.repeats ? sm_Looped : 0);
        going.sound.set_volume(it.volume);
        going.sound.set_frequency(it.pitch);
    }
    std::erase_if(m_going, [&](auto& one) {
        Going& going = one.second;
        // Nobody is left to end it.
        if (going.repeats && !going.ends && !player.is_playing(going.whose))
        {
            going.ends = true;
            going.sound.stop_deferred();
        }
        return !going.sound._feedback();
    });
}
