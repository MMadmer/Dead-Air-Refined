// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sounds of a monster: how many of a kind there may be, and how much each matters, the less the more.
#pragma once

#include "xrCore/Tuning.h"

struct MonsterVoice
{
    u32 variants;
    u32 idle, distant_idle, eat, aggressive, panic, steal, strike, threaten, attack_hit, take_damage, die,
        die_in_anomaly;
    u32 alien_view, invisibility, gravi_wave, telekinesis;
    u32 vampire_grasp, vampire_sucking, vampire_hit, vampire_hunt, growl;
    void Read(const Tuning::Section& in)
    {
        in(variants, "variants");
        in(idle, "idle");
        in(distant_idle, "distant_idle");
        in(eat, "eat");
        in(aggressive, "aggressive");
        in(panic, "panic");
        in(steal, "steal");
        in(strike, "strike");
        in(threaten, "threaten");
        in(attack_hit, "attack_hit");
        in(take_damage, "take_damage");
        in(die, "die");
        in(die_in_anomaly, "die_in_anomaly");
        in(alien_view, "alien_view");
        in(invisibility, "invisibility");
        in(gravi_wave, "gravi_wave");
        in(telekinesis, "telekinesis");
        in(vampire_grasp, "vampire_grasp");
        in(vampire_sucking, "vampire_sucking");
        in(vampire_hit, "vampire_hit");
        in(vampire_hunt, "vampire_hunt");
        in(growl, "growl");
    }
};
inline const Tuning::Table<MonsterVoice> g_monster_voice{"engine_monster_voice"};
