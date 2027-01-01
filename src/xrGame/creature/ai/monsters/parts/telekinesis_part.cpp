// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/telekinesis_part.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "object/ParticlesPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/telekinetic_object.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/monster_voice.h"
#include "xrCore/Tuning.h"

namespace
{
struct HeldThingsRules
{
    u32 longest, longest_of_one;
    float nearest, farthest, raise_speed, throw_speed, height;
    void Read(const Tuning::Section& in)
    {
        in(longest, "longest");
        in(longest_of_one, "longest_of_one");
        in(nearest, "nearest");
        in(farthest, "farthest");
        in(raise_speed, "raise_speed");
        in(throw_speed, "throw_speed", 0.01f);
        in(height, "height");
    }
};
const Tuning::Table<HeldThingsRules> g_held_things{"engine_flying_things_held"};

constexpr u32 sound_of_throw = MonsterSound::eMonsterSoundCustom | 9;
}

void TelekinesisPart::load(pcstr section)
{
    m_particles = pSettings->r_string(section, "Particle_Tele_Object");
    m_hold_sound.create(pSettings->r_string(section, "sound_tele_hold"), st_Effect, SOUND_TYPE_WORLD);
    m_throw_sound.create(pSettings->r_string(section, "sound_tele_throw"), st_Effect, SOUND_TYPE_WORLD);

    m_numbers.most_objects = pSettings->r_u32(section, "Tele_Max_Handled_Objects");
    m_numbers.longest = pSettings->read_if_exists<u32>(section, "Tele_Max_Time", g_held_things->longest);
    m_numbers.hold = pSettings->r_u32(section, "Tele_Time_To_Hold");
    m_numbers.lightest = pSettings->r_float(section, "Tele_Object_Min_Mass");
    m_numbers.heaviest = pSettings->r_float(section, "Tele_Object_Max_Mass");
    m_numbers.radius = pSettings->r_float(section, "Tele_Find_Radius");
    m_numbers.nearest = pSettings->read_if_exists<float>(section, "tele_min_distance", g_held_things->nearest);
    m_numbers.farthest = pSettings->read_if_exists<float>(section, "tele_max_distance", g_held_things->farthest);
    m_numbers.raise_speed = pSettings->read_if_exists<float>(section, "tele_raise_speed", g_held_things->raise_speed);
    m_numbers.throw_speed = pSettings->read_if_exists<float>(section, "tele_fly_velocity", g_held_things->throw_speed);
    m_numbers.height = pSettings->read_if_exists<float>(section, "tele_object_height", g_held_things->height);
}

void TelekinesisPart::reload()
{
    add_sound("sound_tele_attack", g_monster_voice->telekinesis, MonsterSound::eBaseChannel, sound_of_throw);
}

void TelekinesisPart::take(CPhysicsShellHolder& object, float speed, float height, bool rotates)
{
    CTelekineticObject* const taken = held.activate(&object, speed, height, g_held_things->longest_of_one, rotates);
    if (!taken)
        return;
    taken->set_sound(m_hold_sound, m_throw_sound);
    if (CParticlesPlayer* const particles = smart_cast<CParticlesPlayer*>(&object))
        particles->StartParticles(m_particles, Fvector().set(0.f, 0.1f, 0.f), object.ID());
}

void TelekinesisPart::throw_at(CPhysicsShellHolder& object, const Fvector& target)
{
    held.fire_t(&object, target, object.Position().distance_to(target) / m_numbers.throw_speed);
}

void TelekinesisPart::stop_glow(CPhysicsShellHolder& object) const
{
    if (CParticlesPlayer* const particles = smart_cast<CParticlesPlayer*>(&object))
        particles->StopParticles(m_particles, BI_NONE, true);
}

void TelekinesisPart::shout() { body.sound().play(sound_of_throw); }
