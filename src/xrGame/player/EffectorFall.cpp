#include "StdAfx.h"
#include "item/EffectorFall.h"
#include "item/CameraEffector.h"
#include "level/GamePersistent.h"

#define FALL_SPEED 3.5f
#define FALL_MAXDIST 0.15f

CEffectorFall::CEffectorFall(float power, float life_time) : CEffectorCam(eCEFall, life_time)
{
    SetHudAffect(false);
    fPower = (power > 1) ? 1 : ((power < 0) ? 0 : power * power);
    fPhase = 0;
}

bool CEffectorFall::ProcessCam(CameraPose& view)
{
    fPhase += FALL_SPEED * Device.fTimeDelta;
    if (fPhase < 1)
        view.lift(-FALL_MAXDIST * fPower * _sin(M_PI * fPhase + M_PI));
    else
        fLifeTime = -1;
    return TRUE;
}

CEffectorFallRoll::CEffectorFallRoll(float duration)
    : CEffectorCam(eCEFallRoll, duration + 0.2f), m_time(0.f), m_duration(_max(duration, 0.1f))
{
    SetHudAffect(false);
}

bool CEffectorFallRoll::ProcessCam(CameraPose& view)
{
    m_time += Device.fTimeDelta;
    const float k = m_time / m_duration;
    if (k >= 1.f)
    {
        fLifeTime = -1;
        return TRUE;
    }
    // Two soft moves in one duration. The turn runs past the full circle by the overshoot and
    // stops there at the peak time; the rest of the duration eases it back onto 360 degrees -
    // the inertia of a body that does not stop dead at the end of a roll. Both halves use the
    // same start-soft, stop-soft ramp, so the velocity never jumps.
    constexpr float overshoot = 0.025f; // share of a turn past 360 degrees (about 9 degrees)
    constexpr float peak_at = 0.78f; // share of the duration at which the overshoot peaks
    const auto ramp = [](float x) { return x - _sin(PI_MUL_2 * x) / PI_MUL_2; };
    float s;
    if (k < peak_at)
        s = (1.f + overshoot) * ramp(k / peak_at);
    else
        s = (1.f + overshoot) - overshoot * ramp((k - peak_at) / (1.f - peak_at));
    Fmatrix M;
    M.rotation(Fvector().set(1.f, 0.f, 0.f), PI_MUL_2 * s);
    view.step(M);
    return TRUE;
}

CEffectorDOF::CEffectorDOF(const Fvector4& dof) : CEffectorCam(eCEDOF, 100000)
{
    GamePersistent().SetEffectorDOF(Fvector().set(dof.x, dof.y, dof.z));
    m_fPhase = Device.fTimeGlobal + dof.w;
}

bool CEffectorDOF::ProcessCam(CameraPose& view)
{
    if (m_fPhase < Device.fTimeGlobal)
    {
        GamePersistent().RestoreEffectorDOF();
        fLifeTime = -1;
    }
    return TRUE;
}
