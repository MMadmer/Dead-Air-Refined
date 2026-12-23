#include "StdAfx.h"
#include "WeaponStatMgun.h"
#include "Level.h"
#include "entity_alive.h"
#include "HudSound.h"
#include "Actor.h"
#include "ActorEffector.h"
#include "EffectorShot.h"
#include "Weapon.h"

const Fvector& CWeaponStatMgun::get_CurrentFirePoint() { return m_fire_pos; }
const Fmatrix& CWeaponStatMgun::get_ParticlesXFORM() { return m_fire_bone_xform; }
void CWeaponStatMgun::FireStart()
{
    if (m_firing_disabled)
        return;

    m_dAngle.set(0.0f, 0.0f);
    inheritedShooting::FireStart();
}

void CWeaponStatMgun::FireEnd()
{
    m_dAngle.set(0.0f, 0.0f);
    inheritedShooting::FireEnd();
    StopFlameParticles();
    RemoveShotEffector();
}

void CWeaponStatMgun::UpdateFire()
{
    // The section's heat numbers are per frame of a game that runs at 60 of them.
    const float frames = Device.fTimeDelta * 60.f;

    inheritedShooting::UpdateFlameParticles();
    inheritedShooting::UpdateLight();

    if (m_overheat_enabled)
    {
        m_overheat_value -= m_overheat_decr_quant * frames;
        if (m_overheat_value < 100.f)
        {
            if (p_overheat)
            {
                if (p_overheat->IsPlaying())
                    p_overheat->Stop(false);
                CParticlesObject::Destroy(p_overheat);
            }
            if (m_firing_disabled)
                m_firing_disabled = false;
        }
        else {
            if (p_overheat)
            {
                Fmatrix pos;
                pos.set(get_ParticlesXFORM());
                pos.c.set(get_CurrentFirePoint());
                p_overheat->SetXFORM(pos);
            }
        }
    }

    if (!IsWorking())
    {
        m_fire_clock.advance(Device.fTimeDelta, false);
        clamp(m_overheat_value, 0.0f, m_overheat_threshold);
        return;
    }

    if (m_overheat_enabled)
    {
        m_overheat_value += m_overheat_time_quant * frames;
        clamp(m_overheat_value, 0.0f, m_overheat_threshold);

        if (m_overheat_value >= 100.f)
        {
            if (!p_overheat)
            {
                p_overheat = CParticlesObject::Create(m_overheat_particles.c_str(),FALSE);
                Fmatrix pos;
                pos.set(get_ParticlesXFORM());
                pos.c.set(get_CurrentFirePoint());
                p_overheat->SetXFORM(pos);
                p_overheat->Play(false);
            }

            if (m_overheat_value >= m_overheat_threshold)
            {
                m_firing_disabled = true;
                FireEnd();
                m_fire_clock.advance(Device.fTimeDelta, false);
                return;
            }
        }
    }

    m_fire_clock.advance(Device.fTimeDelta, true);
    AimAlong(m_fire_pos, m_fire_dir);
    if (!m_fire_clock.due())
    {
        angle_lerp(m_dAngle.x, 0.f, 5.f, Device.fTimeDelta);
        angle_lerp(m_dAngle.y, 0.f, 5.f, Device.fTimeDelta);
    }
    while (IsWorking() && m_fire_clock.due())
    {
        OnShot();
        m_fire_clock.shot(fOneShotTime);
    }
}

void CWeaponStatMgun::OnShot()
{
    VERIFY(Owner());

    Fvector pos, dir;
    LineOfShot(pos, dir);
    FireBullets(pos, dir, fireDispersionBase, *m_Ammo, Owner()->ID(), ID(), ::Random.randI(0,30));

    StartShotParticles();

    if (m_bLightShotEnabled)
        Light_Start();

    StartFlameParticles();
    StartSmokeParticles(m_fire_pos, zero_vel);
    OnShellDrop(m_fire_pos, zero_vel);

    bool b_hud_mode = (Level().CurrentEntity() == smart_cast<IGameObject*>(Owner()));
    m_sounds.PlaySound("sndShot", m_fire_pos, Owner(), b_hud_mode);

    AddShotEffector();
    m_dAngle.set(::Random.randF(-fireDispersionBase, fireDispersionBase),
        ::Random.randF(-fireDispersionBase, fireDispersionBase));
}

void CWeaponStatMgun::AddShotEffector()
{
    if (OwnerActor())
    {
        CCameraShotEffector* S = smart_cast<CCameraShotEffector*>(OwnerActor()->Cameras().GetCamEffector(eCEShot));
        CameraRecoil camera_recoil;
        //( camMaxAngle,camRelaxSpeed, 0.25f, 0.01f, 0.7f )
        camera_recoil.MaxAngleVert = camMaxAngle;
        camera_recoil.RelaxSpeed = camRelaxSpeed;
        camera_recoil.MaxAngleHorz = 0.25f;
        camera_recoil.StepAngleHorz = ::Random.randF(-1.0f, 1.0f) * 0.01f;
        camera_recoil.DispersionFrac = 0.7f;

        if (!S)
            S = (CCameraShotEffector*)OwnerActor()->Cameras().AddCamEffector(xr_new<CCameraShotEffector>(camera_recoil));
        R_ASSERT(S);
        if (S->m_WeaponID != ID())
        {
            S->Initialize(camera_recoil);
            S->m_WeaponID = ID();
        }
        S->Shot2(0.01f);
    }
}

void CWeaponStatMgun::RemoveShotEffector()
{
    if (OwnerActor())
        OwnerActor()->Cameras().RemoveCamEffector(eCEShot);
}
