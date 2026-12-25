#include "StdAfx.h"
#ifdef DEBUG

#include "PHDebug.h"
#endif
#include "Car.h"
#include "Include/xrRender/Kinematics.h"
#include "xrPhysics/IPHWorld.h"
#include "GameObject.h"
#include "ParticlesObject.h"
#include "xrEngine/Feel_Touch.h"

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
CCar::SExhaust::~SExhaust() { CParticlesObject::Destroy(p_pgobject); }
void CCar::SExhaust::Init()
{
    VERIFY(!physics_world()->Processing());
    pelement = (bone_map.find(bone_id))->second.element;
    IKinematics* K = smart_cast<IKinematics*>(pcar->Visual());
    CBoneData& bone_data = K->LL_GetData(u16(bone_id));
    transform.set(bone_data.bind_transform);
    /// transform.mulA(pcar->XFORM());
    p_pgobject = CParticlesObject::Create(pcar->m_exhaust_particles.c_str(), FALSE);
    Fvector zero_vector;
    zero_vector.set(0.f, 0.f, 0.f);
    p_pgobject->UpdateParent(pcar->XFORM(), zero_vector);
}

void CCar::SExhaust::Update()
{
    VERIFY(!physics_world()->Processing());
    Fmatrix global_transform;
    pelement->InterpolateGlobalTransform(&global_transform);
    global_transform.mulB_43(transform);

    Fvector res_vel;
    pelement->GetPointVel(res_vel, global_transform.c);
    p_pgobject->UpdateParent(global_transform, res_vel);
}

void CCar::SExhaust::Clear() { CParticlesObject::Destroy(p_pgobject); }
void CCar::SExhaust::Play()
{
    VERIFY(!physics_world()->Processing());
    p_pgobject->Play(false);
    Update();
}

void CCar::SExhaust::Stop()
{
    VERIFY(!physics_world()->Processing());
    p_pgobject->Stop();
}
