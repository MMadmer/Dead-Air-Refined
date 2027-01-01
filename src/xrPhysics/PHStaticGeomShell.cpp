#include "StdAfx.h"

#include "IPHStaticGeomShell.h"

#include "ContactEvents.h"
#include "IPhysicsShellHolder.h"
#include "PHLadder.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

#include "Include/xrRender/Kinematics.h"

namespace
{
// A thing that stands until it breaks.
class CStandingBox final : public IPHStaticGeomShell
{
    SPHContactOwner m_contacts;
    Solver::BodyId m_body;
    IKinematics& m_model;

public:
    CStandingBox(IPhysicsShellHolder& holder, IKinematics& model, const Fobb& box, ContactEventFun* listener)
        : m_model(model)
    {
        m_contacts.rules.owner = &holder;
        m_contacts.rules.heard = true;
        m_contacts.listeners.push_back(listener);
        m_contacts.holder = &holder;

        const Solver::Part part{box, GMLib.GetMaterialIdx(g_free_bodies->material.c_str())};
        Solver::BodyDesc desc;
        desc.parts = {&part, 1};
        desc.place = holder.ObjectXFORM();
        desc.motion = Solver::Motion::still;
        desc.classes = 0;
        desc.rules = m_contacts.rules;
        desc.owner = &m_contacts;
        m_body = ph_world->Bodies().add(desc);
        m_model.HoldPose(true);
    }

    ~CStandingBox() override
    {
        m_model.HoldPose(false);
        if (m_body != Solver::BodyId::none)
            ph_world->Bodies().remove(m_body);
    }
};
} // namespace

IPHStaticGeomShell* P_BuildStaticGeomShell(IPhysicsShellHolder* obj, ContactEventFun* listener)
{
    IKinematics* K = obj->ObjectKinematics();
    R_ASSERT2(K, "need visual to build");
    K->CalculateBones(TRUE);

    Fobb box;
    box.xform_set(Fidentity);
    K->GetBox().getradius(box.m_halfsize);
    return xr_new<CStandingBox>(*obj, *K, box, listener);
}

IPHStaticGeomShell* P_BuildLeaderGeomShell(IClimableObject& ladder, const Fmatrix& place, const Fobb& box)
{
    return xr_new<CPHLadder>(ladder, place, box);
}

void DestroyStaticGeomShell(IPHStaticGeomShell*& p) { xr_delete(p); }
