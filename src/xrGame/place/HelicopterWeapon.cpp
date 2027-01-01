#include "StdAfx.h"
#include "place/helicopter.h"
#include "base/xrMessages.h"
#include "Include/xrRender/Kinematics.h"
#include "object/BoneMount.h"
#include "base/combat/Turret.h"
#include "base/combat/WeaponMount.h"
#include "object/Entity.h"
#include "item/Explosive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/HudSound.h"
#include "object/MountedGun.h"
#include "item/RocketLauncher.h"
#include "object/ShootingObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\helicopter.ltx
struct HelicopterFire
{
    float trail_slowest, rocket_over_pod;

    void Read(const Tuning::Section& in)
    {
        in(trail_slowest, "trail_slowest");
        in(rocket_over_pod, "rocket_over_pod");
    }
};
const Tuning::Table<HelicopterFire> g_helicopter_fire{"engine_helicopter_fire"};
} // namespace

void CHelicopter::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CExplosive::OnEvent(event);
    switch (event.type)
    {
    case GE_OWNERSHIP_TAKE: CRocketLauncher::AttachRocket(event.as<GameEvent::Object>().id, this); break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        bool bLaunch = (event.type == GE_LAUNCH_ROCKET);
        CRocketLauncher::DetachRocket(event.as<GameEvent::Release>().item, bLaunch);
    }
    break;
    }
}

// Whether the gun is in a burst rather than in the silence between two; the silence comes first.
bool CHelicopter::MGunBurst(const float dt)
{
    if (m_fire_time <= 0.f || m_no_fire_time <= 0.f)
        return true;

    m_burst_time += dt;
    // It changes over only while the gun is asked to fire.
    if (IsWorking() && m_burst_time > (m_burst ? m_fire_time : m_no_fire_time))
    {
        m_burst = !m_burst;
        m_burst_time = 0.f;
    }
    return m_burst;
}

// The gunner's sight does not wait for the barrel: within the tolerance the rounds go to the enemy.
combat::Line CHelicopter::GunLine()
{
    combat::Line line = m_mount.aim();
    line.direction = Fvector().sub(m_enemy.destEnemyPos, line.position).normalize_safe();
    return line;
}

void CHelicopter::Shoot(const combat::Line& line)
{
    if (!m_enemy.bUseFireTrail)
    {
        inheritedGun::Shoot(line);
        return;
    }

    // The trail runs over the enemy: from half of its length on one side of him to half of it on the other.
    const float speed = std::max(g_helicopter_fire->trail_slowest, GetCurrVelocity());
    const float left = m_enemy.fire_trail_length_curr - (Device.fTimeGlobal - m_enemy.fStartFireTime) * speed;
    if (left < 0.f)
    {
        MGunFireEnd();
        return;
    }

    Fvector strike = m_enemy.destEnemyPos;
    Fvector along = Fvector().sub(strike, line.position);
    along.y = 0.f;
    along.normalize_safe();
    strike.mad(along, m_enemy.fire_trail_length_curr / 2.f - left);
    strike.add(Fvector().random_point(m_fire_trace_width));
    inheritedGun::Shoot({line.position, Fvector().sub(strike, line.position).normalize_safe()});
}

void CHelicopter::MGunFireStart()
{
    if (!m_use_mgun_on_attack)
        return;

    if (FALSE == IsWorking() && m_enemy.bUseFireTrail)
    {
        // start calc fire trail
        m_enemy.fStartFireTime = Device.fTimeGlobal;
        Fvector fp = get_CurrentFirePoint();
        Fvector ep = m_enemy.destEnemyPos;

        // calc min firetrail length
        float h = fp.y - ep.y;
        if (h > 0.0f)
        {
            float dl = h * tan(m_mount.turret().barrel().limits.y);
            float ds = fp.distance_to_xz(ep);
            if (ds > dl)
            {
                float half_trail = ds - dl;
                m_enemy.fire_trail_length_curr = half_trail * 2.0f;
                clamp(m_enemy.fire_trail_length_curr, 0.0f, m_enemy.fire_trail_length_des);
            }
            else
                m_enemy.fire_trail_length_curr = m_enemy.fire_trail_length_des;
        }
        else
            m_enemy.fire_trail_length_curr = m_enemy.fire_trail_length_des;
    }

    CShootingObject::FireStart();
}

void CHelicopter::MGunFireEnd()
{
    FireEnd();
    m_enemy.fStartFireTime = -1.0f;
}

bool between(const float& src, const float& min, const float& max) { return ((src > min) && (src < max)); }
void CHelicopter::UpdateWeapons()
{
    if (isOnAttack())
        m_mount.look_at(m_enemy.destEnemyPos);
    else
        m_mount.look_ahead();
    m_mount.update(Device.fTimeDelta);

    if (isOnAttack())
    {
        if (m_mount.turret().reaches() && m_mount.turret().on_target(deg2rad(m_barrel_dir_tolerance)))
        {
            float d = XFORM().c.distance_to_xz(m_enemy.destEnemyPos);

            if (between(d, m_min_mgun_dist, m_max_mgun_dist))
                MGunFireStart();

            if (between(d, m_min_rocket_dist, m_max_rocket_dist) &&
                (Device.dwTimeGlobal - m_last_rocket_attack > m_time_between_rocket_attack))
            {
                if (m_syncronize_rocket)
                {
                    startRocket(1);
                    startRocket(2);
                }
                else
                {
                    if (m_last_launched_rocket == 1)
                        startRocket(2);
                    else
                        startRocket(1);
                }

                m_last_rocket_attack = Device.dwTimeGlobal;
            }
        }
        else
        {
            MGunFireEnd();
        }
    }
    else
        MGunFireEnd();

    const bool burst = MGunBurst(Device.fTimeDelta);
    UpdateGun(Device.fTimeDelta, burst && IsWorking());
}

void CHelicopter::startRocket(u16 idx)
{
    if (!m_use_rocket_on_attack || !getRocketCount())
        return;

    // Above the bone: a rocket must not touch the helicopter.
    m_rocket_pods[idx - 1].update();
    combat::Line line = m_rocket_pods[idx - 1].aim();
    line.position.y += g_helicopter_fire->rocket_over_pod;
    line.direction = Fvector().sub(m_enemy.destEnemyPos, line.position).normalize_safe();

    LaunchRocket(*this, line, ID());
    dropCurrentRocket();

    m_last_launched_rocket = idx;
    HUD_SOUND_ITEM::PlaySound(m_sndShotRocket, line.position, this, false);
}
