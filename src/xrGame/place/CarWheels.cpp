#include "StdAfx.h"
#include "place/Car.h"
#include "place/car_parts.h"
#include "Include/xrRender/Kinematics.h"
#include "xrPhysics/PhysicsShell.h"
#include "place/CarDamageParticles.h"
#include "place/DamagableItem.h"
#include "object/PhysicsShellHolder.h"
#include "alife/xrServer_Objects_ALife.h"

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
    const CarBreakage& breakage = *g_car_breakage;
    float sf, df;
    switch (level)
    {
    case 1:
        joint->GetJointSDfactors(sf, df);
        sf /= breakage.wheel_damaged[0];
        df *= breakage.wheel_damaged[1];
        joint->SetJointSDfactors(sf, df);
        car->m_damage_particles.PlayWheel1(car, bone_id);
        break;
    case 2:

        Fvector v;

        joint->GetAxisDirDynamic(1, v);

        v[0] += breakage.axis_off;
        v[1] += breakage.axis_off;
        v[2] += breakage.axis_off;
        VERIFY(v.magnitude() > EPS_S);
        v.normalize();

        joint->SetAxisDir(v, 1);
        joint->GetJointSDfactors(sf, df);
        sf /= breakage.wheel_broken[0];
        df *= breakage.wheel_broken[1];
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
