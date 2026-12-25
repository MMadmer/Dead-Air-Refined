#include "StdAfx.h"
#include "place/WeaponStatMgun.h"
#include "object/entity_alive.h"
#include "player/EffectorShot.h"
#include "object/BoneMount.h"
#include "item/CameraEffector.h"
#include "base/combat/CameraRecoil.h"
#include "base/combat/WeaponMount.h"
#include "object/GameObject.h"
#include "object/IPlayer.h"
#include "object/MountedGun.h"
#include "object/ParticlesObject.h"
#include "object/ShootingObject.h"

void CWeaponStatMgun::FireStart()
{
    if (!m_firing_disabled)
        inheritedShooting::FireStart();
}

void CWeaponStatMgun::FireEnd()
{
    inheritedShooting::FireEnd();
    RemoveShotEffector(gunner());
}

void CWeaponStatMgun::UpdateFire()
{
    if (gunner() || IsWorking())
        m_mount.update(Device.fTimeDelta);
    if (m_overheat_enabled)
        UpdateHeat(Device.fTimeDelta);
    UpdateGun(Device.fTimeDelta, IsWorking());
}

void CWeaponStatMgun::UpdateHeat(const float dt)
{
    // The section's heat numbers are per frame of a game that runs at 60 of them.
    const float frames = dt * 60.f;
    // Smoke is seen from here on, and an overheated gun fires again below it.
    constexpr float hot = 100.f;

    m_overheat_value -= m_overheat_decr_quant * frames;
    if (m_overheat_value < hot)
    {
        StopOverheatParticles();
        m_firing_disabled = false;
    }
    if (IsWorking())
        m_overheat_value += m_overheat_time_quant * frames;
    clamp(m_overheat_value, 0.f, m_overheat_threshold);

    if (IsWorking() && m_overheat_value >= hot)
    {
        if (!p_overheat)
        {
            p_overheat = CParticlesObject::Create(m_overheat_particles.c_str(), FALSE);
            p_overheat->SetXFORM(m_mount.muzzle());
            p_overheat->Play(false);
        }
        if (m_overheat_value >= m_overheat_threshold)
        {
            m_firing_disabled = true;
            FireEnd();
        }
    }
    if (p_overheat)
        p_overheat->SetXFORM(m_mount.muzzle());
}

void CWeaponStatMgun::StopOverheatParticles()
{
    if (!p_overheat)
        return;
    if (p_overheat->IsPlaying())
        p_overheat->Stop(false);
    CParticlesObject::Destroy(p_overheat);
}

void CWeaponStatMgun::Shoot(const combat::Line& line)
{
    inheritedShooting::Shoot(line);
    AddShotEffector();
}

void CWeaponStatMgun::AddShotEffector()
{
    CEntityAlive* const shooter = gunner();
    if (IPlayer* const actor = player_of(shooter))
    {
        CCameraShotEffector* S = smart_cast<CCameraShotEffector*>(actor->Cameras().GetCamEffector(eCEShot));
        CameraRecoil camera_recoil;
        //( camMaxAngle,camRelaxSpeed, 0.25f, 0.01f, 0.7f )
        camera_recoil.MaxAngleVert = camMaxAngle;
        camera_recoil.RelaxSpeed = camRelaxSpeed;
        camera_recoil.MaxAngleHorz = 0.25f;
        camera_recoil.StepAngleHorz = ::Random.randF(-1.0f, 1.0f) * 0.01f;
        camera_recoil.DispersionFrac = 0.7f;

        if (!S)
            S = (CCameraShotEffector*)actor->Cameras().AddCamEffector(xr_new<CCameraShotEffector>(camera_recoil));
        R_ASSERT(S);
        if (S->m_WeaponID != ID())
        {
            S->Initialize(camera_recoil);
            S->m_WeaponID = ID();
        }
        S->Shot2(0.01f);
    }
}

void CWeaponStatMgun::RemoveShotEffector(CEntityAlive* const gunner)
{
    if (IPlayer* const actor = player_of(gunner))
        actor->Cameras().RemoveCamEffector(eCEShot);
}
