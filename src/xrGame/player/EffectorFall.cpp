#include "StdAfx.h"
#include "item/EffectorFall.h"
#include "item/CameraEffector.h"
#include "level/GamePersistent.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\player_view.ltx
struct PlayerLandingDipData
{
    float speed, depth;

    void Read(const Tuning::Section& in)
    {
        in(speed, "speed", 1.f);
        in(depth, "depth");
    }
};
const Tuning::Table<PlayerLandingDipData> g_player_landing_dip{"engine_player_landing_dip"};
} // namespace

CEffectorFall::CEffectorFall(float power, float life_time) : CEffectorCam(eCEFall, life_time)
{
    SetHudAffect(false);
    fPower = (power > 1) ? 1 : ((power < 0) ? 0 : power * power);
    fPhase = 0;
}

bool CEffectorFall::ProcessCam(CameraPose& view)
{
    fPhase += g_player_landing_dip->speed * Device.fTimeDelta;
    if (fPhase < 1)
        view.lift(-g_player_landing_dip->depth * fPower * _sin(M_PI * fPhase + M_PI));
    else
        fLifeTime = -1;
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
