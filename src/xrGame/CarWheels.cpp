#include "StdAfx.h"
#ifdef DEBUG

#include "PHDebug.h"
#endif
#include "Car.h"
#include "Include/xrRender/Kinematics.h"
#include "xrPhysics/PhysicsShell.h"
#include "CarDamageParticles.h"
#include "DamagableItem.h"
#include "PhysicsShellHolder.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"
#include "xrEngine/Feel_Touch.h"

bool CCar::WheelHit(float P, s16 element, ALife::EHitType hit_type)
{
    xr_map<u16, SWheel>::iterator i = m_wheels_map.find(element);
    if (i != m_wheels_map.end())
    {
        i->second.Hit(P);
        return true;
    }
    else
        return false;
}
void CCar::SWheel::Init()
{
    joint = car->m_pPhysicsShell->get_Joint(bone_id);
    if (joint)
        joint->SetBackRef(&joint);
}

void CCar::SWheel::ApplyDamage(u16 level)
{
    inherited::ApplyDamage(level);
    if (!joint)
        return;
    if (level == 0)
        return;
    float sf, df;
    switch (level)
    {
    case 1:
        joint->GetJointSDfactors(sf, df);
        sf /= 20.f;
        df *= 4.f;
        joint->SetJointSDfactors(sf, df);
        car->m_damage_particles.PlayWheel1(car, bone_id);
        break;
    case 2:

        Fvector v;

        joint->GetAxisDirDynamic(1, v);

        v[0] += 0.1f;
        v[1] += 0.1f;
        v[2] += 0.1f;
        VERIFY(v.magnitude() > EPS_S);
        v.normalize();

        joint->SetAxisDir(v, 1);
        joint->GetJointSDfactors(sf, df);
        sf /= 30.f;
        df *= 8.f;
        joint->SetJointSDfactors(sf, df);
        car->m_damage_particles.PlayWheel2(car, bone_id);
        break;
    default: NODEFAULT;
    }
}

void CCar::SWheel::SaveNetState(NET_Packet& P)
{
    CSE_ALifeCar::SWheelState ws;
    ws.health = Health();
    ws.write(P);
}

void CCar::SWheel::RestoreNetState(const CSE_ALifeCar::SWheelState& a_state)
{
    SetHealth(a_state.health);
    RestoreEffect();
}
