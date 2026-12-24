#include "StdAfx.h"
#include "flesh.h"
#include "ai_space.h"
#include "ai/monsters/brains.h"
#include "ai/monsters/monster_velocity_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

CAI_Flesh::CAI_Flesh()
{
    Brain.reset(xr_new<CMonsterBrain>(this, Brains::flesh));

    m_fEyeShiftYaw = PI_DIV_6;

    CControlled::init_external(this);
}

CAI_Flesh::~CAI_Flesh() = default;
bool CAI_Flesh::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return (FALSE);

    return TRUE;
}

void CAI_Flesh::Load(LPCSTR section)
{
    inherited::Load(section);

    PostLoad(section);
}

// возвращает true, если после выполнения этой функции необходимо прервать обработку
// т.е. если активирована последовательность
void CAI_Flesh::CheckSpecParams(u32 spec_params)
{
    if ((spec_params & ASP_DRAG_CORPSE) == ASP_DRAG_CORPSE)
        anim().SetCurAnim(eAnimDragCorpse);

    if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
    {
        com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));
    }

    if ((spec_params & ASP_BACK_ATTACK) == ASP_BACK_ATTACK)
    {
        com_man().seq_run(anim().get_motion_id(eAnimAttackFromBack));
    }

    if ((spec_params & ASP_THREATEN) == ASP_THREATEN)
        anim().SetCurAnim(eAnimThreaten);
}

////////////////////////////////////////////////////////////////////////////////////////////////
// Функция ConeSphereIntersection
// Пересечение конуса (не ограниченного) со сферой
// Необходима для определения пересечения копыта плоти с баунд-сферой крысы
// Параметры: ConeVertex - вершина конуса, ConeAngle - угол конуса (между поверхностью и высотой)
// ConeDir - направление конуса, SphereCenter - центр сферы, SphereRadius - радиус сферы
bool CAI_Flesh::ConeSphereIntersection(
    Fvector ConeVertex, float ConeAngle, Fvector ConeDir, Fvector SphereCenter, float SphereRadius)
{
    float fInvSin = 1.0f / _sin(ConeAngle);
    float fCosSqr = _cos(ConeAngle) * _cos(ConeAngle);

    Fvector kCmV;
    kCmV.sub(SphereCenter, ConeVertex);
    Fvector kD = kCmV;
    Fvector tempV = ConeDir;
    tempV.mul(SphereRadius * fInvSin);
    kD.add(tempV);

    float fDSqrLen = kD.square_magnitude();
    float fE = kD.dotproduct(ConeDir);
    if (fE > 0.0f && fE * fE >= fDSqrLen * fCosSqr)
    {
        float fSinSqr = _sin(ConeAngle) * _sin(ConeAngle);

        fDSqrLen = kCmV.square_magnitude();
        fE = -kCmV.dotproduct(ConeDir);
        if (fE > 0.0f && fE * fE >= fDSqrLen * fSinSqr)
        {
            float fRSqr = SphereRadius * SphereRadius;
            return fDSqrLen <= fRSqr;
        }
        else
            return true;
    }

    return false;
}
