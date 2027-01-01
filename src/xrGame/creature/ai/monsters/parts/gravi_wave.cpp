// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/gravi_wave.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "player/Actor.h"
#include "item/inventory_item.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "object/PhysicsShellHolder.h"
#include "creature/sound_player.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "object/ai/perception/eye.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/ParticlesPlayer.h"
#include "object/ShootingObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "creature/ai/monsters/monster_voice.h"
#include "xrCore/Tuning.h"

namespace
{
struct GraviWaveRules
{
    float nearest, farthest_of_radius, rest_for_impulse, height, sound_over;
    shared_str motion_in_three;
    void Read(const Tuning::Section& in)
    {
        in(nearest, "nearest");
        in(farthest_of_radius, "farthest_of_radius");
        in(rest_for_impulse, "rest_for_impulse");
        in(height, "height");
        in(sound_over, "sound_over");
        in(motion_in_three, "motion_in_three");
    }
};
const Tuning::Table<GraviWaveRules> g_gravi_wave{"engine_gravi_wave"};

constexpr u32 sound_of_wave = MonsterSound::eMonsterSoundCustom | 8;
}

void GraviWave::load(pcstr section)
{
    m_particles = pSettings->r_string(section, "Particle_Gravi_Wave");
    m_particles_prepare = pSettings->r_string(section, "Particle_Gravi_Prepare");
    m_sound.create(pSettings->r_string(section, "sound_gravi_wave"), st_Effect, SOUND_TYPE_WORLD);

    m_numbers.speed = pSettings->r_float(section, "Gravi_Speed");
    m_numbers.step = pSettings->r_float(section, "Gravi_Step");
    m_numbers.hold = pSettings->r_u32(section, "Gravi_Time_To_Hold");
    m_numbers.radius = pSettings->r_float(section, "Gravi_Radius");
    m_numbers.impulse_to_objects = pSettings->r_float(section, "Gravi_Impulse_To_Objects");
    m_numbers.impulse_to_enemy = pSettings->r_float(section, "Gravi_Impulse_To_Enemy");
    m_numbers.power = pSettings->r_float(section, "Gravi_Hit_Power");
    m_numbers.nearest = pSettings->read_if_exists<float>(section, "Gravi_MinDist", g_gravi_wave->nearest);
    m_numbers.farthest = pSettings->read_if_exists<float>(
        section, "Gravi_MaxDist", m_numbers.radius * g_gravi_wave->farthest_of_radius);
    const u32 usual_rest =
        u32(std::round(m_numbers.impulse_to_enemy / m_numbers.power * g_gravi_wave->rest_for_impulse));
    m_numbers.rest = pSettings->read_if_exists<u32>(section, "Gravi_Cooldown", usual_rest);

    // Who has no motion for the wave itself sends it with the three of getting ready for it.
    m_in_three = !xr_strcmp(body.anim().prefix(eAnimGraviFire), g_gravi_wave->motion_in_three);
    m_ordered = false;
}

void GraviWave::reload()
{
    add_sound("sound_gravi_attack", g_monster_voice->gravi_wave, MonsterSound::eBaseChannel, sound_of_wave);
}

void GraviWave::prepare()
{
    CActor* const actor = Actor();
    if (actor && body.EnemyMan.get_enemy() == actor)
    {
        actor->CParticlesPlayer::StartParticles(
            m_particles_prepare, Fvector().set(0.f, 0.1f, 0.f), actor->ID());
    }
}

void GraviWave::stop_preparing()
{
    if (CActor* const actor = Actor())
        actor->CParticlesPlayer::StopParticles(m_particles_prepare, BI_NONE, true);
}

void GraviWave::send()
{
    const float height = g_gravi_wave->height;
    m_enemy = body.EnemyMan.get_enemy();
    m_from.mad(body.Position(), body.drive().frame().up, height);
    m_to = body.EnemyMan.known_position();
    m_to.y += height;
    m_at = m_from;
    m_moved = Device.dwTimeGlobal;

    stop_preparing();
    body.sound().play(sound_of_wave);
}

void GraviWave::update_frame()
{
    const CEntityAlive* const enemy = m_enemy;
    if (!enemy)
        return;
    if (enemy->getDestroy() || m_from.distance_to(m_at) > m_from.distance_to(m_to))
    {
        m_enemy = nullptr;
        return;
    }

    const float way = float(Device.dwTimeGlobal - m_moved) * m_numbers.speed / 1000.f;
    if (way < m_numbers.step)
        return;

    const Fvector at = Fvector().mad(m_at, Fvector().sub(m_to, m_at).normalize(), way);
    Fvector to_enemy;
    enemy->Center(to_enemy);
    to_enemy.sub(at).normalize();
    if (strikes(*enemy, at, to_enemy))
    {
        body.HitEntity(enemy, m_numbers.power, m_numbers.impulse_to_enemy, Fvector().set(0.f, 0.f, 1.f),
            ALife::eHitTypeExplosion, false);
        m_enemy = nullptr;
        return;
    }

    m_at = at;
    m_moved = Device.dwTimeGlobal;
    show(to_enemy);
    throw_about();
}

bool GraviWave::strikes(const CEntityAlive& enemy, const Fvector& at, const Fvector& to_enemy)
{
    collide::rq_result met;
    return Level().ObjectSpace.RayPick(at, to_enemy, m_numbers.step, collide::rqtBoth, met, nullptr) &&
        met.O == &enemy && met.range < m_numbers.step && body.eye().sees(&enemy);
}

void GraviWave::show(const Fvector& direction)
{
    Fmatrix place;
    place.identity();
    place.k.set(direction);
    Fvector::generate_orthonormal_basis_normalized(place.k, place.j, place.i);
    place.translate_over(m_at);
    CParticlesObject* const particles = CParticlesObject::Create(m_particles, TRUE);
    particles->UpdateParent(place, zero_vel);
    particles->Play(false);

    const Fvector over = Fvector().set(m_at.x, m_at.y + g_gravi_wave->sound_over, m_at.z);
    if (m_sound._feedback())
        m_sound.set_position(over);
    else
        m_sound.play_at_pos(nullptr, over);
}

void GraviWave::throw_about()
{
    m_nearest.clear();
    Level().ObjectSpace.GetNearest(m_nearest, m_at, m_numbers.radius, nullptr);
    for (IGameObject* const near_by : m_nearest)
    {
        CPhysicsShellHolder* const object = smart_cast<CPhysicsShellHolder*>(near_by);
        if (!object || !object->m_pPhysicsShell || is_quest_item(object))
            continue;
        const Fvector away = Fvector().sub(object->Position(), m_at).normalize();
        CPhysicsShell& shell = *object->m_pPhysicsShell;
        shell.applyImpulse(away, m_numbers.impulse_to_objects * shell.getMass());
    }
}
