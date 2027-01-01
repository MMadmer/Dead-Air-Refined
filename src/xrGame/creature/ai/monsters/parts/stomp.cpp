// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/stomp.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/ai_monster_effector.h"
#include "player/Actor.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/da_snow_deformers.h"
#include "object/soft_ground.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/xr_level_controller.h"
#include "base/actor_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace
{
struct StompRules
{
    float throws_within, throw_speed, throw_lift, crater_radius, push_speed, place_height, view_jolt;
    void Read(const Tuning::Section& in)
    {
        in(throws_within, "throws_within");
        in(throw_speed, "throw_speed");
        in(throw_lift, "throw_lift");
        in(crater_radius, "crater_radius");
        in(push_speed, "push_speed");
        in(place_height, "place_height");
        in(view_jolt, "view_jolt");
    }
};
const Tuning::Table<StompRules> g_stomp{"engine_stomp"};
} // namespace

void Stomp::load(pcstr section)
{
    body.load_effector(section, "threaten_effector", m_effector);

    m_hit_sound.create(pSettings->r_string(section, "sound_threaten_hit"), st_Effect, SOUND_TYPE_WORLD);
    m_start_sound.create(
        pSettings->r_string(section, "sound_threaten_start"), st_Effect, SOUND_TYPE_MONSTER_ATTACKING);

    m_damage = pSettings->r_float(section, "HugeKick_Damage");
    m_particles = pSettings->r_string(section, "HugeKick_Particles");
    read_distance(section, "HugeKick_MinMaxDist", m_min_distance, m_max_distance);
    read_delay(section, "HugeKick_MinMaxDelay", m_min_delay, m_max_delay);
    m_slow_down = pSettings->r_u32(section, "HugeKick_Time_SlowDown");
}

void Stomp::reinit() { m_next = 0; }

bool Stomp::may_start(ControlCom::EControlType move)
{
    if (move != ControlCom::eControlThreaten)
        return true;
    if (m_next > time() || !body.EnemyMan.get_enemy())
        return false;

    const float distance = body.EnemyMan.known_position().distance_to(body.Position());
    return distance >= m_min_distance && distance <= m_max_distance;
}

void Stomp::on_start(ControlCom::EControlType move)
{
    if (move != ControlCom::eControlThreaten)
        return;
    m_start_sound.play_at_pos(&body, get_head_position(&body));
    m_next = time() + Random.randI(m_min_delay, m_max_delay);
}

void Stomp::on_threat()
{
    throw_objects();

    const Fvector place = Fvector().mad(body.Position(), body.drive().frame().up, g_stomp->place_height);
    m_hit_sound.play_at_pos(&body, place);
    body.PlayParticles(m_particles, place, body.Direction());
    // The stomp leaves a crater in the snow or in soft ground, where it lands on them.
    da_snow_deform_crater(body.Position(), g_stomp->crater_radius);
    soft_ground::blast(body.Position(), g_stomp->crater_radius);

    CActor* const actor = const_cast<CActor*>(smart_cast<const CActor*>(body.EnemyMan.get_enemy()));
    if (actor && !(actor->MovingState() & (ACTOR_DEFS::mcJump | ACTOR_DEFS::mcFall)))
        strike(*actor);
}

void Stomp::throw_objects()
{
    const Fvector up = body.drive().frame().up;
    m_nearest.clear();
    Level().ObjectSpace.GetNearest(m_nearest, body.Position(), g_stomp->throws_within, nullptr);
    for (IGameObject* const near_by : m_nearest)
    {
        CPhysicsShellHolder* const object = smart_cast<CPhysicsShellHolder*>(near_by);
        if (!object || !object->m_pPhysicsShell)
            continue;

        Fvector direction = Fvector().mad(object->Position(), up, g_stomp->throw_lift);
        direction.sub(body.Position());
        direction.normalize();
        object->m_pPhysicsShell->applyImpulse(
            direction, g_stomp->throw_speed * object->m_pPhysicsShell->getMass());
    }
}

void Stomp::strike(CActor& actor)
{
    const float distance = actor.Position().distance_to(body.Position());
    float power = m_damage - m_damage * distance / m_max_distance;
    clamp(power, 0.f, 1.f);

    Actor()->Cameras().AddCamEffector(xr_new<CMonsterEffectorHit>(m_effector.ce_time, m_effector.ce_amplitude * power,
        m_effector.ce_period_number, m_effector.ce_power * power));
    Actor()->Cameras().AddPPEffector(xr_new<CMonsterEffector>(
        m_effector.ppi, m_effector.time, m_effector.time_attack, m_effector.time_release, power));

    if (CCameraBase* const camera = actor.cam_Active())
    {
        camera->Move(Random.randI(2) ? kRIGHT : kLEFT, Random.randF(g_stomp->view_jolt * power));
        camera->Move(Random.randI(2) ? kUP : kDOWN, Random.randF(g_stomp->view_jolt * power));
    }

    Actor()->lock_accel_for(m_slow_down);

    SHit hit;
    hit.whoID = body.ID();
    hit.weaponID = body.ID();
    const BodyFrame frame = body.drive().frame();
    hit.dir.add(frame.flat(Fvector().sub(actor.Position(), body.Position())), frame.up);
    hit.dir.normalize_safe();
    hit.power = power;
    hit.boneID = smart_cast<IKinematics*>(actor.Visual())->LL_GetBoneRoot();
    hit.p_in_bone_space.set(0.f, 0.f, 0.f);
    hit.impulse = g_stomp->push_speed * actor.character_physics_support()->movement()->GetMass();
    hit.hit_type = ALife::eHitTypeExplosion;
    Level().Post(GameEvent::Hit(actor.ID(), hit));
}
