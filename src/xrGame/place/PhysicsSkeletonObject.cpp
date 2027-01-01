#include "StdAfx.h"
#include "place/PhysicsSkeletonObject.h"

#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/PHSynchronize.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/xr_collide_form.h"
#include "base/Hit.h"
#include "object/GameObject.h"
#include "object/gore.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"

CPhysicsSkeletonObject::CPhysicsSkeletonObject() {}
CPhysicsSkeletonObject::~CPhysicsSkeletonObject() {}
bool CPhysicsSkeletonObject::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);

    inherited::net_Spawn(DC);
    xr_delete(CForm);
    CForm = xr_new<CCF_Skeleton>(this);
    m_gore = xr_make_unique<gore::Body>(*this, false);
    CPHSkeleton::Spawn(e);
    setVisible(TRUE);
    setEnabled(TRUE);
    if (!PPhysicsShell()->isBreakable())
        SheduleUnregister();
    return TRUE;
}

void CPhysicsSkeletonObject::SpawnInitPhysics(CSE_Abstract* D)
{
    CreatePhysicsShell(D);
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    if (K)
    {
        K->CalculateBones_Invalidate();
        K->CalculateBones(TRUE);
    }
}

void CPhysicsSkeletonObject::net_Destroy()
{
    inherited::net_Destroy();
    CPHSkeleton::RespawnInit();
}

void CPhysicsSkeletonObject::Load(LPCSTR section)
{
    inherited::Load(section);
    CPHSkeleton::Load(section);
}

void CPhysicsSkeletonObject::CreatePhysicsShell(CSE_Abstract* e)
{
    CSE_PHSkeleton* po = smart_cast<CSE_PHSkeleton*>(e);
    if (m_pPhysicsShell)
        return;
    if (!Visual())
        return;
    m_pPhysicsShell = P_build_Shell(this, !po->_flags.test(CSE_PHSkeleton::flActive));
}

void CPhysicsSkeletonObject::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    CPHSkeleton::Update(dt);
}

void CPhysicsSkeletonObject::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    CPHSkeleton::SaveNetState(P);
}

bool CPhysicsSkeletonObject::net_SaveRelevant()
{
    return TRUE; //! m_flags.test(CSE_ALifeObjectPhysic::flSpawnCopy);
}

bool CPhysicsSkeletonObject::UsedAI_Locations() { return (FALSE); }
void CPhysicsSkeletonObject::UpdateCL()
{
    inherited::UpdateCL();
    if (m_gore->flesh() && m_pPhysicsShell)
    {
        if (m_gore->gives() && m_gore->tear(*m_pPhysicsShell))
            PHSplit();
        m_gore->bleed();
    }
    PHObjectPositionUpdate();
}

void CPhysicsSkeletonObject::TakeHit(SHit& hit)
{
    m_gore->strike(hit);
    inherited::TakeHit(hit);
}

void CPhysicsSkeletonObject::PHHit(SHit& hit)
{
    // The impulse of a hit is meant for a whole body.
    if (m_gore->flesh() && m_pPhysicsShell)
        hit.impulse = std::min({hit.impulse, hit.power * gore::g_tearing->momentum,
            m_pPhysicsShell->getMass() * gore::g_tearing->thrown});
    inherited::PHHit(hit);
}

void CPhysicsSkeletonObject::PHObjectPositionUpdate()
{
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());
    }
}
