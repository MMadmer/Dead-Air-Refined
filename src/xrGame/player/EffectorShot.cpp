// EffectorShot.cpp: implementation of the CCameraShotEffector class.
//
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "player/EffectorShot.h"
#include "item/Weapon.h"
#include "item/CameraEffector.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\player_view.ltx
struct PlayerRecoilData
{
    float heavy_fault, light_fault;
    Fvector2 at_the_top;

    void Read(const Tuning::Section& in)
    {
        in(heavy_fault, "heavy_fault");
        in(light_fault, "light_fault");
        in(at_the_top, "at_the_top");
    }
};
const Tuning::Table<PlayerRecoilData> g_player_recoil{"engine_player_recoil"};
} // namespace

//-----------------------------------------------------------------------------
// Weapon shot effector
//-----------------------------------------------------------------------------
CWeaponShotEffector::CWeaponShotEffector()
{
    Reset();
}

void CWeaponShotEffector::Initialize(const CameraRecoil& cam_recoil)
{
    m_cam_recoil = cam_recoil;
    Reset();
}

void CWeaponShotEffector::Reset()
{
    m_angle_vert = 0.0f;
    m_angle_horz = 0.0f;

    m_prev_angle_vert = 0.0f;
    m_prev_angle_horz = 0.0f;

    m_delta_vert = 0.0f;
    m_delta_horz = 0.0f;

    m_LastSeed = 0;
    m_single_shot = false;
    m_first_shot = false;
    m_actived = false;
    m_shot_end = true;
}

void CWeaponShotEffector::Shot(CWeapon* weapon)
{
    R_ASSERT(weapon);
    m_shot_numer = weapon->ShotsFired() - 1;
    if (m_shot_numer <= 0)
    {
        m_shot_numer = 0;
        Reset();
    }
    m_single_shot = (weapon->GetCurrentFireMode() == 1);

    constexpr u32 highRecoilMask = 1u << 6;
    constexpr u32 mediumRecoilMask = 1u << 7;
    const u32 condition = weapon->GetConditionType();
    float conditionRecoil = 1.f;
    if (condition & highRecoilMask)
        conditionRecoil += g_player_recoil->heavy_fault;
    if (condition & mediumRecoilMask)
        conditionRecoil += g_player_recoil->light_fault;

    // The state of the weapon and the steadiness of the hands act on the throw of a shot, not on its growth in a burst.
    const SilencerDef& silencer = weapon->Silencing();
    Shot2(m_cam_recoil.climb(m_shot_numer, silencer.recoil * conditionRecoil * m_recoil_coeff, silencer.recoil_growth));
}

void CWeaponShotEffector::Shot2(float angle)
{
    m_angle_vert +=
        angle * (m_cam_recoil.DispersionFrac + m_Random.randF(-1.0f, 1.0f) * (1.0f - m_cam_recoil.DispersionFrac));

    clamp(m_angle_vert, -m_cam_recoil.MaxAngleVert, m_cam_recoil.MaxAngleVert);
    if (fis_zero(m_angle_vert - m_cam_recoil.MaxAngleVert))
    {
        m_angle_vert *= m_Random.randF(g_player_recoil->at_the_top.x, g_player_recoil->at_the_top.y);
    }

    float rdm = m_Random.randF(-1.0f, 1.0f);
    m_angle_horz += (m_angle_vert / m_cam_recoil.MaxAngleVert) * rdm * m_cam_recoil.StepAngleHorz;
    m_angle_horz *= m_recoil_coeff;

    clamp(m_angle_horz, -m_cam_recoil.MaxAngleHorz, m_cam_recoil.MaxAngleHorz);

    m_first_shot = true;
    m_actived = true;
    m_shot_end = false;
}

void CWeaponShotEffector::Relax()
{
    float time_to_relax = _abs(m_angle_vert) / m_cam_recoil.RelaxSpeed;
    float relax_speed_horz = (fis_zero(time_to_relax)) ? 0.0f : _abs(m_angle_horz) / time_to_relax;

    float dt = Device.fTimeDelta;

    if (m_angle_horz >= 0.0f) // h
    {
        m_angle_horz -= relax_speed_horz * dt;
    }
    else
    {
        m_angle_horz += relax_speed_horz * dt;
    }

    if (m_angle_vert >= 0.0f) // v
    {
        m_angle_vert -= m_cam_recoil.RelaxSpeed * dt;
        if (m_angle_vert < 0.0f)
        {
            m_angle_vert = 0.0f;
            m_actived = false;
        }
    }
    else
    {
        m_angle_vert += m_cam_recoil.RelaxSpeed * dt;
        if (m_angle_vert > 0.0f)
        {
            m_angle_vert = 0.0f;
            m_actived = false;
        }
    }
}

void CWeaponShotEffector::Update()
{
    if (m_actived && m_cam_recoil.ReturnMode /*|| m_single_shot*/)
    {
        Relax();
    }

    if (!m_cam_recoil.ReturnMode && m_shot_end && !m_single_shot)
    {
        m_actived = false;
    }

    m_delta_vert = m_angle_vert - m_prev_angle_vert;
    m_delta_horz = m_angle_horz - m_prev_angle_horz;

    m_prev_angle_vert = m_angle_vert;
    m_prev_angle_horz = m_angle_horz;

}

void CWeaponShotEffector::GetDeltaAngle(Fvector& angle)
{
    angle.x = -m_angle_vert;
    angle.y = -m_angle_horz;
    angle.z = 0.0f;
}

void CWeaponShotEffector::GetLastDelta(Fvector& delta_angle)
{
    delta_angle.x = -m_delta_vert;
    delta_angle.y = -m_delta_horz;
    delta_angle.z = 0.0f;
}

void CWeaponShotEffector::SetRndSeed(s32 Seed)
{
    if (m_LastSeed == 0)
    {
        m_LastSeed = Seed;
        //		m_Random.seed		(Seed);
        m_Random.seed(Device.dwFrame);
    }
}

void CWeaponShotEffector::ChangeHP(float* pitch, float* yaw)
{
    *pitch -= m_delta_vert; // y = pitch = p = vert
    *yaw -= m_delta_horz; // x = yaw   = h = horz

}

//-----------------------------------------------------------------------------
// Camera shot effector
//-----------------------------------------------------------------------------

CCameraShotEffector::CCameraShotEffector(const CameraRecoil& cam_recoil) : CEffectorCam(eCEShot, 100000.0f)
{
    CWeaponShotEffector::Initialize(cam_recoil);
    m_pActor = nullptr;
}

CCameraShotEffector::~CCameraShotEffector() {}
bool CCameraShotEffector::ProcessCam(CameraPose& view)
{
    if (m_pActor)
        m_recoil_coeff = m_pActor->m_fRecoilCoeff;
    Update();
    return TRUE;
}
