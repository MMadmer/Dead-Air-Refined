#include "StdAfx.h"
#include "MosquitoBald.h"
#include "ParticlesObject.h"
#include "Level.h"
#include "PhysicsShellHolder.h"
#include "xrEngine/xr_collide_form.h"

CMosquitoBald::CMosquitoBald()
{
    m_fHitImpulseScale = 1.f;
    m_bLastBlowoutUpdate = false;
}

CMosquitoBald::~CMosquitoBald() {}
void CMosquitoBald::Load(LPCSTR section) { inherited::Load(section); }
bool CMosquitoBald::BlowoutState()
{
    bool result = inherited::BlowoutState();
    if (!result)
    {
        m_bLastBlowoutUpdate = false;
        UpdateBlowout();
    }
    else if (!m_bLastBlowoutUpdate)
    {
        m_bLastBlowoutUpdate = true;
        UpdateBlowout();
    }

    return result;
}

void CMosquitoBald::Affect(SZoneObjectInfo* O)
{
    CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>(O->object);
    if (!pGameObject)
        return;

    if (O->zone_ignore)
        return;

    Fvector P;
    XFORM().transform_tiny(P, GetCForm()->getSphere().P);

    Fvector hit_dir;
    hit_dir.set(::Random.randF(-.5f, .5f), ::Random.randF(.0f, 1.f), ::Random.randF(-.5f, .5f));
    hit_dir.normalize();

    Fvector position_in_bone_space;

    VERIFY(!pGameObject->getDestroy());

    float dist = pGameObject->Position().distance_to(P) - pGameObject->Radius();
    float power = Power(dist > 0.f ? dist : 0.f, Radius());
    float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();

    if (power > 0.01f)
    {
        position_in_bone_space.set(0.f, 0.f, 0.f);
        CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, position_in_bone_space, impulse, m_eHitTypeBlowout);
        PlayHitParticles(pGameObject);
    }
}

void CMosquitoBald::UpdateSecondaryHit()
{
    if (m_dwAffectFrameNum == Device.dwFrame)
        return;

    m_dwAffectFrameNum = Device.dwFrame;
    if (Device.dwPrecacheFrame)
        return;

    Fvector P;
    XFORM().transform_tiny(P, GetCForm()->getSphere().P);

    for (const SZoneObjectInfo& info : m_ObjectInfoMap)
    {
        if (info.zone_ignore || info.object->getDestroy())
            continue;
        CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>(info.object);
        if (!pGameObject)
            continue;

        const float dist = pGameObject->Position().distance_to(P) - pGameObject->Radius();
        const float power = m_fSecondaryHitPower * RelativePower(dist > 0.f ? dist : 0.f, Radius());
        if (power < 0.f)
            continue;

        const float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();
        for (u32 step = 0; step < m_affect_steps; ++step)
        {
            Fvector hit_dir;
            hit_dir.set(::Random.randF(-.5f, .5f), ::Random.randF(.0f, 1.f), ::Random.randF(-.5f, .5f));
            hit_dir.normalize();
            CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, zero_vel, impulse, m_eHitTypeBlowout);
        }
    }
}
